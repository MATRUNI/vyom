#include "internal.h"
#include "fs.h"
#include "platform.h"
#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static char* call_activity_dir(const char *method_name)
{
    jobject act = android_get_activity();
    if (!act) return NULL;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return NULL;

    char *out = NULL;
    jclass act_cls = (*env)->GetObjectClass(env, act);
    jmethodID dir_mid = (*env)->GetMethodID(env, act_cls, method_name, "()Ljava/io/File;");
    if (dir_mid)
    {
        jobject file_obj = (*env)->CallObjectMethod(env, act, dir_mid);
        if (file_obj)
        {
            jclass file_cls = (*env)->GetObjectClass(env, file_obj);
            jmethodID path_mid = (*env)->GetMethodID(env, file_cls, "getAbsolutePath", "()Ljava/lang/String;");
            if (path_mid)
            {
                jstring jpath = (jstring)(*env)->CallObjectMethod(env, file_obj, path_mid);
                if (jpath)
                {
                    const char *utf8 = (*env)->GetStringUTFChars(env, jpath, NULL);
                    if (utf8)
                    {
                        out = strdup(utf8);
                        (*env)->ReleaseStringUTFChars(env, jpath, utf8);
                    }
                    (*env)->DeleteLocalRef(env, jpath);
                }
            }
            (*env)->DeleteLocalRef(env, file_cls);
            (*env)->DeleteLocalRef(env, file_obj);
        }
    }
    (*env)->DeleteLocalRef(env, act_cls);
    android_detach_env(attached);
    return out;
}

char* platform_path_get_special(const char *name)
{
    if (!name) return NULL;
    if (strcasecmp(name, "temp") == 0 || strcasecmp(name, "tmp") == 0)
        return call_activity_dir("getCacheDir");

    // home, user, appdata, localappdata, desktop, documents, downloads
    return call_activity_dir("getFilesDir");
}

char* platform_fs_get_drives(void)
{
    static char json[1024];
    char *root = call_activity_dir("getFilesDir");
    if (!root) return "[]";

    unsigned long long total = 0, free_b = 0;
    struct statvfs st;
    if (statvfs(root, &st) == 0)
    {
        total = (unsigned long long)st.f_blocks * st.f_frsize;
        free_b = (unsigned long long)st.f_bavail * st.f_frsize;
    }

    snprintf(json, sizeof(json),
             "[{\"mount\":\"%s\",\"type\":\"internal\",\"total\":%llu,\"free\":%llu}]",
             root, total, free_b);
    free(root);
    return json;
}

/* ==========================================================================
 * File System Watcher (reused from linux/fs.c, using pthread + poll)
 * ========================================================================== */

#define MAX_WATCHES 8
#define MAX_SUBWATCHES 256

typedef struct {
    int wd;
    char dir[512];
} inotify_subwatch_t;

typedef struct {
    int watch_id;
    int fd;
    int stop_pipe[2];
    pthread_t thread;
    bool recursive;
    inotify_subwatch_t subs[MAX_SUBWATCHES];
    int sub_count;
} fs_watcher_t;

static fs_watcher_t g_watchers[MAX_WATCHES] = {0};

static const char* find_subwatch_dir(fs_watcher_t *w, int wd)
{
    for (int i = 0; i < w->sub_count; i++)
    {
        if (w->subs[i].wd == wd) return w->subs[i].dir;
    }
    return NULL;
}

static void add_watch_dir(fs_watcher_t *w, const char *dir_path)
{
    if (w->sub_count >= MAX_SUBWATCHES) return;

    int res = inotify_add_watch(w->fd, dir_path, IN_CREATE | IN_MODIFY | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO);
    if (res < 0) return;

    w->subs[w->sub_count].wd = res;
    snprintf(w->subs[w->sub_count].dir, sizeof(w->subs[w->sub_count].dir), "%s", dir_path);
    w->sub_count++;

    if (w->recursive)
    {
        DIR *dir = opendir(dir_path);
        if (!dir) return;

        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL)
        {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            char sub_dir[512];
            snprintf(sub_dir, sizeof(sub_dir), "%s/%s", dir_path, entry->d_name);

            struct stat st;
            if (lstat(sub_dir, &st) == 0 && S_ISDIR(st.st_mode))
                add_watch_dir(w, sub_dir);
        }
        closedir(dir);
    }
}

static void handle_inotify_buffer(fs_watcher_t *w, const char *buf, ssize_t len)
{
    ssize_t offset = 0;
    while (offset < len)
    {
        const struct inotify_event *ev = (const struct inotify_event *)(buf + offset);
        offset += (ssize_t)sizeof(*ev) + ev->len;

        const char *dir = find_subwatch_dir(w, ev->wd);
        if (!dir) continue;

        char full_path[1024];
        if (ev->len > 0 && ev->name[0] != '\0')
            snprintf(full_path, sizeof(full_path), "%s/%s", dir, ev->name);
        else
            snprintf(full_path, sizeof(full_path), "%s", dir);

        const char *event_str = NULL;
        if (ev->mask & (IN_MOVED_FROM | IN_MOVED_TO)) event_str = "rename";
        else if (ev->mask & IN_CREATE) event_str = "create";
        else if (ev->mask & IN_MODIFY) event_str = "modify";
        else if (ev->mask & IN_DELETE) event_str = "delete";

        if (w->recursive && (ev->mask & IN_ISDIR) && (ev->mask & (IN_CREATE | IN_MOVED_TO)))
            add_watch_dir(w, full_path);

        if (event_str != NULL)
            fs_on_watch_event(w->watch_id, full_path, event_str);
    }
}

static void* watch_thread_fn(void *arg)
{
    fs_watcher_t *w = (fs_watcher_t *)arg;
    struct pollfd fds[2] = { { .fd = w->fd, .events = POLLIN }, { .fd = w->stop_pipe[0], .events = POLLIN } };
    while (poll(fds, 2, -1) > 0)
    {
        if(fds[1].revents & POLLIN) break;
        if(fds[0].revents & POLLIN)
        {
            union {
                char buf[4096];
                struct inotify_event align;
            } buffer;
            ssize_t len;
            while ((len = read(w->fd, buffer.buf, sizeof(buffer.buf))) > 0)
            {
                handle_inotify_buffer(w, buffer.buf, len);
            }
        }
    }
    return NULL;
}

int platform_fs_watch(const char *path, bool recursive)
{
    if (!path || !*path)
        return -1;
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
    if(w->fd < 0) return -1;
    if(pipe(w->stop_pipe) != 0) 
    { 
        close(w->fd); 
        return -1; 
    }
    w->watch_id = slot+1;
    w->recursive = recursive;
    w->sub_count = 0;

    add_watch_dir(w,path);
    if(w->sub_count==0)
    {
        close(w->fd);
        close(w->stop_pipe[0]);
        close(w->stop_pipe[1]);
        w->watch_id = 0; 
        return -1;
    }
    
    if (pthread_create(&w->thread, NULL, watch_thread_fn, w) != 0) 
    {
        w->watch_id = 0;
        close(w->fd);
        close(w->stop_pipe[0]);
        close(w->stop_pipe[1]);
        return -1;
    }

    return w->watch_id;
}

bool platform_fs_unwatch(int watch_id)
{
    if (watch_id < 1 || watch_id > MAX_WATCHES) return false;

    fs_watcher_t *w = &g_watchers[watch_id - 1];
    if (w->watch_id == 0) return false;
    char b = 1;
    ssize_t ret;
    do {
        ret = write(w->stop_pipe[1], &b, 1);
    } while (ret < 0 && errno == EINTR);

    if (ret != 1) return false;

    if (pthread_join(w->thread, NULL) != 0) return false;
    if (w->fd >= 0) close(w->fd);
    if (w->stop_pipe[0] >= 0) close(w->stop_pipe[0]);
    if (w->stop_pipe[1] >= 0) close(w->stop_pipe[1]);
    memset(w, 0, sizeof(*w));
    return true;
}

void platform_fs_watch_cleanup_all(void)
{
    for (int i = 0; i < MAX_WATCHES; i++) {
        if (g_watchers[i].watch_id != 0)
            platform_fs_unwatch(g_watchers[i].watch_id);
    }
}
