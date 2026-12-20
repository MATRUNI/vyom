#define _POSIX_C_SOURCE 200809L
#include "internal.h"
#include "fs.h"
#include <stdio.h>
#include <string.h>
#include <mntent.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
#include <sys/inotify.h>
#include <glib-unix.h>
#include <errno.h>

#define MAX_WATCHES 8
#define MAX_SUBWATCHES 256

typedef struct {
    int wd;
    char dir[512];
} inotify_subwatch_t;

typedef struct {
    int watch_id;
    int fd;
    guint source_id;
    bool recursive;
    inotify_subwatch_t subs[MAX_SUBWATCHES];
    int sub_count;
} fs_watcher_t;

static fs_watcher_t g_watchers[MAX_WATCHES] = {0};

static const char* find_subwatch_dir(fs_watcher_t *w, int wd)
{
    for(int i=0;i<w->sub_count;i++)
    {
        if(w->subs[i].wd == wd) return w->subs[i].dir;
    }
    return NULL;
}

void add_watch_dir(fs_watcher_t *w, const char *dir_path)
{
    if(w->sub_count>=MAX_SUBWATCHES) return;

    int res = inotify_add_watch(w->fd, dir_path, IN_CREATE | IN_MODIFY | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    if(res<0) return;

    w->subs[w->sub_count].wd = res;
    snprintf(w->subs[w->sub_count].dir,sizeof(w->subs[w->sub_count].dir),"%s",dir_path);
    w->sub_count++;
    if(w->recursive)
    {
        DIR *dir = opendir(dir_path);
        if(dir==NULL) return;

        struct dirent *entry;
        while((entry = readdir(dir))!=NULL)
        {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            char sub_dir[512];
            snprintf(sub_dir,sizeof(sub_dir),"%s/%s",dir_path,entry->d_name);

            struct stat st;

            if (lstat(sub_dir, &st) == 0 && S_ISDIR(st.st_mode)) add_watch_dir(w, sub_dir);
        }
        closedir(dir);
    }
}

static gboolean on_inotify_readable(gint fd, GIOCondition cond, gpointer user_data)
{
    fs_watcher_t *w = (fs_watcher_t *)user_data;

    if (cond & (G_IO_ERR | G_IO_HUP | G_IO_NVAL)) return G_SOURCE_REMOVE;

    union {
        char buf[4096];
        struct inotify_event align;
    } buffer;

    ssize_t len;

    while ((len = read(fd, buffer.buf, sizeof(buffer.buf))) > 0) 
    {
        ssize_t offset = 0;

        while (offset < len) 
        {
            struct inotify_event *ev = (struct inotify_event *)(buffer.buf + offset);
            offset += sizeof(*ev) + ev->len;
            const char *dir = find_subwatch_dir(w, ev->wd);

            if (dir == NULL) continue;
            char full_path[1024];

            if (ev->len > 0 && ev->name[0] != '\0') g_snprintf(full_path, sizeof(full_path),"%s/%s", dir, ev->name);
            else g_strlcpy(full_path, dir, sizeof(full_path));

            const char *event_str = NULL;

            if (ev->mask & (IN_MOVED_FROM | IN_MOVED_TO)) event_str = "rename";
            else if (ev->mask & IN_CREATE) event_str = "create";
            else if (ev->mask & IN_MODIFY) event_str = "modify";
            else if (ev->mask & IN_DELETE) event_str = "delete";

            if (w->recursive && (ev->mask & IN_ISDIR) && (ev->mask & (IN_CREATE | IN_MOVED_TO))) 
                add_watch_dir(w, full_path);

            if (event_str != NULL) fs_on_watch_event(w->watch_id,full_path,event_str);
        }
    }

    if (len < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        return G_SOURCE_REMOVE;
    return G_SOURCE_CONTINUE;
}

char* platform_path_get_special(const char *name)
{
    const char *path = NULL;

    if (g_ascii_strcasecmp(name, "home") == 0 || g_ascii_strcasecmp(name, "user") == 0)
        path = g_get_home_dir();
    else if (g_ascii_strcasecmp(name, "appdata") == 0)
        path = g_get_user_config_dir(); // ~/.config
    else if (g_ascii_strcasecmp(name, "localappdata") == 0)
        path = g_get_user_data_dir();   // ~/.local/share
    else if (g_ascii_strcasecmp(name, "desktop") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_DESKTOP);
    else if (g_ascii_strcasecmp(name, "documents") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS);
    else if (g_ascii_strcasecmp(name, "downloads") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    else if (g_ascii_strcasecmp(name, "pictures") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_PICTURES);
    else if (g_ascii_strcasecmp(name, "videos") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_VIDEOS);
    else if (g_ascii_strcasecmp(name, "music") == 0)
        path = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
    else if (g_ascii_strcasecmp(name, "temp") == 0 || g_ascii_strcasecmp(name, "tmp") == 0)
        path = g_get_tmp_dir();

    return path ? g_strdup(path) : NULL;
}

char* platform_fs_get_drives(void)
{
    FILE *mtab = setmntent("/proc/mounts", "r");
    if (!mtab) mtab = setmntent("/etc/mtab", "r");
    if (!mtab) return "[]";

    static char json[4096];

    int p = sprintf(json, "[");
    bool first = true;
    struct mntent *ent;

    while ((ent = getmntent(mtab)) != NULL)
    {
        // Only real storage devices (starting with /dev/ or root /)
        if (strncmp(ent->mnt_fsname, "/dev/", 5) == 0 || strcmp(ent->mnt_dir, "/") == 0)
        {
            if (strstr(ent->mnt_fsname, "/dev/loop")) continue; // Skip snap/loop mounts

            struct statvfs st;
            unsigned long long total = 0, free_b = 0;
            if (statvfs(ent->mnt_dir, &st) == 0)
            {
                total = (unsigned long long)st.f_blocks * st.f_frsize;
                free_b = (unsigned long long)st.f_bavail * st.f_frsize;
            }

            const char *type = "fixed";
            if (strstr(ent->mnt_dir, "/media/") || strstr(ent->mnt_dir, "/mnt/"))
                type = "removable";

            if (!first) json[p++] = ',';
            first = false;

            p += sprintf(json + p, "{\"mount\":\"%s\",\"type\":\"%s\",\"total\":%llu,\"free\":%llu}",
                         ent->mnt_dir, type, total, free_b);
        }
    }

    endmntent(mtab);
    json[p++] = ']';
    json[p] = '\0';
    return json;
}

int platform_fs_watch(const char *path, bool recursive)
{
    int slot = -1;
    for(int i =0;i<MAX_WATCHES;i++)
    {
        if(g_watchers[i].watch_id==0)
        {
            slot = i;
            break;
        }
    }
    if (slot==-1) return -1;
    fs_watcher_t *w = &g_watchers[slot];
    w->fd = inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    if(w->fd<0) return -1;
    w->watch_id = slot+1;
    w->recursive = recursive;
    w->sub_count = 0;

    add_watch_dir(w,path);
    if(w->sub_count==0)
    {
        close(w->fd); 
        w->watch_id = 0; 
        return -1;
    }
    w->source_id = g_unix_fd_add(w->fd,G_IO_IN,on_inotify_readable,w);
    if(w->sub_count==0)
    {
        close(w->fd);
        w->watch_id=0;
        return -1;
    }
    return w->watch_id;
}

bool platform_fs_unwatch(int watch_id)
{
    if(watch_id<=0) return false;
    int slot = -1;
    for(int i=0;i<MAX_WATCHES;i++)
    {
        if(g_watchers[i].watch_id==watch_id)
        {
            slot=i;
            break;
        }
    }
    if(slot==-1) return false;
    fs_watcher_t *w = &g_watchers[slot];
    g_source_remove(w->source_id);
    close(w->fd);
    w->watch_id=0;
    return true;
}

void platform_fs_watch_cleanup_all(void)
{
    for(int i=0; i<MAX_WATCHES;i++)
    {
        if(g_watchers[i].watch_id!=0)
        {
            platform_fs_unwatch(g_watchers[i].watch_id);
        }
    }
}