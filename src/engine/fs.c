#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "platform.h"
#include "fs.h"
#include "json_util.h"
#include "scope.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <inttypes.h>
#include <sys/stat.h>
#include <dirent.h>

#if defined(_WIN32)
  #include <windows.h>
  #include <direct.h>
  #define vyom_stat _stat64
  #define vyom_stat_struct struct _stat64
  #define vyom_fseek _fseeki64
  #ifndef S_ISDIR
    #define S_ISDIR(m) (((m) & _S_IFDIR) != 0)
  #endif
#else
  #define vyom_stat stat
  #define vyom_stat_struct struct stat
  #define vyom_fseek fseeko
#endif

// 1. Metadata: getFileInfo
void handle_fs_file_info(const char *args, ipc_reply_t *reply) 
{
    char path[1024];
    if (!json_get_string(args, "path", path, sizeof(path))) 
    {
        ipc_reply_error(reply, "Missing 'path' argument");
        return;
    }
    if (!scope_allow_fs(path, false)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

    vyom_stat_struct st;
    if (vyom_stat(path, &st) == 0) 
    {
        char json[256];
        bool is_dir = S_ISDIR(st.st_mode);
        snprintf(json, sizeof(json),
                 "{\"exists\": true, \"size\": %" PRIu64 ", \"isDir\": %s}",
                 (uint64_t)st.st_size, is_dir ? "true" : "false");
        ipc_reply_send(reply, json);
    } 
    else 
    {
        ipc_reply_send(reply, "{\"exists\": false, \"size\": 0, \"isDir\": false}");
    }
}

// 2. The Hybrid Chunk Reader (Header\nRawData)
void handle_fs_read_chunk(const char *args, ipc_reply_t *reply) 
{
    char path[1024];
    if (!json_get_string(args, "path", path, sizeof(path))) 
    {
        ipc_reply_error(reply, "Missing 'path' argument");
        return;
    }
    if (!scope_allow_fs(path, false)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

    uint64_t offset = json_get_uint64(args, "offset", 0);
    uint64_t length = json_get_uint64(args, "length", 65536);
    if (length == 0) length = 65536;
    if (length > 4 * 1024 * 1024) length = 4 * 1024 * 1024; // 4MB safe cap

    // 1. Get total file size
    vyom_stat_struct st;
    uint64_t total_size = 0;
    if (vyom_stat(path, &st) == 0) 
    {
        total_size = (uint64_t)st.st_size;
    }

    // 2. Open file
    FILE *fp = fopen(path, "rb");
    if (!fp) 
    {
        ipc_reply_error(reply, "Failed to open file");
        return;
    }

    // 3. 64-bit Seek
    if (vyom_fseek(fp, (off_t)offset, SEEK_SET) != 0) 
    {
        fclose(fp);
        ipc_reply_error(reply, "Failed to seek file");
        return;
    }

    // 4. Header buffer: "offset=...,len=...,total=...,eof=...\n"
    char header[128];
    // Allocate buffer for header + raw data payload
    char *payload = malloc(sizeof(header) + length + 1);
    if (!payload) 
    {
        fclose(fp);
        ipc_reply_error(reply, "Out of memory");
        return;
    }

    // 5. Read raw chunk directly into memory after header
    // Temporary read into buffer:
    size_t bytes_read = fread(payload + sizeof(header), 1, length, fp);
    bool eof = feof(fp) || ((offset + bytes_read) >= total_size);
    fclose(fp);

    // Format the first-line header
    int hlen = snprintf(header, sizeof(header),
                        "offset=%" PRIu64 ",len=%llu,total=%" PRIu64 ",eof=%d\n",
                        offset, (unsigned long long)bytes_read, total_size, eof ? 1 : 0);

    // Shift payload so raw data directly follows header
    memmove(payload + hlen, payload + sizeof(header), bytes_read);
    memcpy(payload, header, hlen);
    payload[hlen + bytes_read] = '\0';

    // Send Header + Raw Data (NO JSON ESCAPING ON DATA!)
    ipc_reply_send(reply, payload);
    free(payload);
}

// 3. Write / Append Text
void handle_fs_write_text(const char *args, ipc_reply_t *reply) 
{
    char path[1024];
    if (!json_get_string(args, "path", path, sizeof(path))) 
    {
        ipc_reply_error(reply, "Missing 'path' argument");
        return;
    }
    if (!scope_allow_fs(path, true)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

    bool append = json_get_bool(args, "append", false);

    size_t content_cap = strlen(args) + 1;
    char *content = malloc(content_cap);
    if (!content) 
    {
        ipc_reply_error(reply, "Out of memory");
        return;
    }

    if (!json_get_string(args, "content", content, content_cap)) 
    {
        content[0] = '\0';
    }

    FILE *fp = fopen(path, append ? "ab" : "wb");
    if (!fp) 
    {
        free(content);
        ipc_reply_error(reply, "Failed to open file for writing");
        return;
    }

    size_t len = strlen(content);
    size_t written = fwrite(content, 1, len, fp);
    fclose(fp);
    free(content);

    char json[128];
    snprintf(json, sizeof(json), "{\"success\": true, \"bytesWritten\": %llu}", (unsigned long long)written);
    ipc_reply_send(reply, json);
}

// 4. Read Directory Contents
void handle_fs_read_dir(const char *args, ipc_reply_t *reply) 
{
    char path[1024];
    if (!json_get_string(args, "path", path, sizeof(path))) 
    {
        ipc_reply_error(reply, "Missing 'path' argument");
        return;
    }
    if (!scope_allow_fs(path, false)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

    uint64_t offset = json_get_uint64(args, "offset", 0);
    uint64_t limit  = json_get_uint64(args, "limit", 500);
    if (limit == 0 || limit > 500) limit = 500; // 500 items comfortably fit in 64KB

    DIR *d = opendir(path);
    if (!d) 
    {
        ipc_reply_error(reply, "Failed to open directory");
        return;
    }

    char json[65536];
    size_t len = 0;
    json[len++] = '[';

    uint64_t skipped = 0;
    uint64_t count = 0;
    bool first = true;
    struct dirent *entry;

    while ((entry = readdir(d)) != NULL) 
    {
        // Skip current (.) and parent (..) directory entries
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) 
            continue;

        // Paging: skip the first 'offset' valid entries
        if (skipped < offset) 
        {
            skipped++;
            continue;
        }

        // Paging: reached requested page limit
        if (count >= limit) 
            break;

        // Bounds safety: reserve 512 bytes for this entry + closing ']'
        if (len + 512 >= sizeof(json)) 
            break;

        // Build full path to stat the entry
        char full_path[2048];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);

        vyom_stat_struct st;
        bool is_dir = false;
        uint64_t size = 0;

        if (vyom_stat(full_path, &st) == 0) 
        {
            is_dir = S_ISDIR(st.st_mode);
            size = (uint64_t)st.st_size;
        }

        len += snprintf(json + len, sizeof(json) - len,
                        "%s{\"name\":\"%s\",\"isDir\":%s,\"size\":%" PRIu64 "}",
                        first ? "" : ",",
                        entry->d_name,
                        is_dir ? "true" : "false",
                        size);
        first = false;
        count++;
    }

    closedir(d);

    json[len++] = ']';
    json[len] = '\0';

    ipc_reply_send(reply, json);
}

// The single DRY helper: handles path extraction & reply
static void handle_path_op(const char *args, ipc_reply_t *reply, const char *err_msg, int (*op)(const char *)) 
{
    char path[1024];
    if (!json_get_string(args, "path", path, sizeof(path))) {
        ipc_reply_error(reply, "Missing 'path' argument");
        return;
    }
    if (!scope_allow_fs(path, true)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

    if (op(path) == 0) {
        ipc_reply_send(reply, "{\"success\": true}");
    } else {
        ipc_reply_error(reply, err_msg);
    }
}

static int op_create_file(const char *path) {
    FILE *fp = fopen(path, "ab");
    if (!fp) return -1;
    fclose(fp);
    return 0;
}

static int op_create_dir(const char *path) 
{
    #if defined(_WIN32)
        return _mkdir(path);
    #else
        return mkdir(path, 0755);
    #endif
}

// 5. Create empty file (works for any extension, like Linux touch)
void handle_fs_create_file(const char *args, ipc_reply_t *reply) 
{
    handle_path_op(args, reply, "Failed to create file", op_create_file);
}

// 6. Create directory
void handle_fs_create_dir(const char *args, ipc_reply_t *reply) 
{
    handle_path_op(args, reply, "Failed to create directory", op_create_dir);
}

// 7. Remove file or empty directory
void handle_fs_remove(const char *args, ipc_reply_t *reply) 
{
    handle_path_op(args, reply, "Failed to remove path", remove);
}

// 8. Rename / Move File or Directory
void handle_fs_rename(const char *args, ipc_reply_t *reply) 
{
    char from[1024];
    char to[1024];
    if (!json_get_string(args, "from", from, sizeof(from))) 
    {
        ipc_reply_error(reply, "Missing 'from' argument");
        return;
    }

    if (!json_get_string(args, "to", to, sizeof(to)))
    {
        ipc_reply_error(reply, "Missing 'to' argument");
        return;
    }
    if (!scope_allow_fs(from, true) || !scope_allow_fs(to, true)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }

#if defined(_WIN32)
    // MoveFileExA with MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED
    // safely handles replacing existing target and cross-drive volume moves
    if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) 
        ipc_reply_send(reply, "{\"success\": true}"); 
    else 
        ipc_reply_error(reply, "Failed to rename or move path");
#else
    if (rename(from, to) == 0) 
        ipc_reply_send(reply, "{\"success\": true}");
    else 
        ipc_reply_error(reply, "Failed to rename or move path");
#endif
}

// 8b. Copy file (guarded by Vyom Scope)
void handle_fs_copy(const char *args, ipc_reply_t *reply)
{
    char src[512] = {0};
    char dst[512] = {0};
    if (!json_get_string(args, "src", src, sizeof(src)) ||
        !json_get_string(args, "dst", dst, sizeof(dst)))
    {
        ipc_reply_error(reply, "Missing 'src' or 'dst' parameter");
        return;
    }
    if (!scope_allow_fs(src, false) || !scope_allow_fs(dst, true))
    {
        ipc_reply_error(reply, "Permission denied by Vyom Scope");
        return;
    }
#ifdef _WIN32
    wchar_t wsrc[512] = {0}, wdst[512] = {0};
    MultiByteToWideChar(CP_UTF8, 0, src, -1, wsrc, 511);
    MultiByteToWideChar(CP_UTF8, 0, dst, -1, wdst, 511);
    if (CopyFileW(wsrc, wdst, FALSE))
        ipc_reply_send(reply, "{\"success\": true}");
    else
        ipc_reply_error(reply, "Failed to copy file");
#else
    FILE *in = fopen(src, "rb");
    if (!in) { ipc_reply_error(reply, "Failed to open source file"); return; }
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); ipc_reply_error(reply, "Failed to open destination file"); return; }

    char buf[65536];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
    {
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    }
    if (ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;

    if (ok) ipc_reply_send(reply, "{\"success\": true}");
    else ipc_reply_error(reply, "Failed to copy file");
#endif
}

// 9. Get Mounted Storage Drives / Disks
void handle_fs_get_drives(const char *args, ipc_reply_t *reply) 
{
    (void)args;
    char *json = platform_fs_get_drives();
    if (json) 
    {
        ipc_reply_send(reply, json);
    } 
    else ipc_reply_send(reply, "[]");
}

// 10. File watcher
void handle_fs_watch(const char *args, ipc_reply_t *reply)
{
    char path[512];
    if(!json_get_string(args,"path", path, sizeof(path)))
    {
        ipc_reply_error(reply,"Missing 'path' argument.");
        return;
    }
    if (!scope_allow_fs(path, false)) { ipc_reply_error(reply, "Permission denied by Vyom Scope"); return; }
    bool recursive = json_get_bool(args,"recursive", true);
    int watch_id = platform_fs_watch(path,recursive);
    if(watch_id<=0)
    {
        ipc_reply_error(reply, "Failed to watch path.");
        return;
    }
    char reply_buffer[64];
    snprintf(reply_buffer,sizeof(reply_buffer), "{\"watchId\": %d}",watch_id);
    ipc_reply_send(reply,reply_buffer);
}

void handle_fs_unwatch(const char *args, ipc_reply_t *reply)
{
    uint64_t watch_id = json_get_uint64(args, "watchId", 0);
    if(platform_fs_unwatch((int) watch_id))
    {
        ipc_reply_send(reply, "{\"success\": true}");
        return;
    }
    ipc_reply_send(reply,"{\"success\": false}");
}

void fs_on_watch_event(int watchId, const char *path, const char *event)
{
    char json[1024];
    snprintf(json,sizeof(json),"{\"watchId\": %d, \"path\": \"%s\", \"event\": \"%s\"}",watchId,path,event);
    platform_app_emit("fs:change",json);
}
