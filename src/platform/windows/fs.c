#include "internal.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <shlobj.h>

#define MAX_WIN_WATCHES 8

typedef struct {
    int watch_id;
    HANDLE hDir;
    HANDLE hThread;
    HANDLE hStopEvent;
    bool recursive;
    char root_dir[512];
} win32_watcher_t;

typedef struct {
    int watch_id;
    char path[1024];
    const char *event;
} fs_ui_msg_t;

static win32_watcher_t g_watchers[MAX_WIN_WATCHES] = {0};

static const char* map_win_action(DWORD action)
{
    switch (action)
    {
        case FILE_ACTION_ADDED:            return "create";
        case FILE_ACTION_REMOVED:          return "delete";
        case FILE_ACTION_MODIFIED:         return "modify";
        case FILE_ACTION_RENAMED_OLD_NAME:
        case FILE_ACTION_RENAMED_NEW_NAME: return "rename";
        default:                           return NULL;
    }
}

static DWORD WINAPI watch_thread_proc(LPVOID param)
{
    win32_watcher_t *w = (win32_watcher_t *)param;
    HANDLE hDataEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!hDataEvent) return 0;

    DWORD buf[1024]; // 4-byte aligned for FILE_NOTIFY_INFORMATION
    DWORD notify_filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME  | FILE_NOTIFY_CHANGE_LAST_WRITE;

    while (WaitForSingleObject(w->hStopEvent, 0) != WAIT_OBJECT_0)
    {
        OVERLAPPED ov = {0};
        ov.hEvent = hDataEvent;
        ResetEvent(hDataEvent);

        DWORD bytes = 0;
        if (!ReadDirectoryChangesW(w->hDir, buf, sizeof(buf),w->recursive ? TRUE : FALSE, notify_filter, &bytes, &ov, NULL)) break;

        HANDLE waits[2] = { w->hStopEvent, hDataEvent };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr != WAIT_OBJECT_0 + 1)
            break; // Stop event or error

        if (!GetOverlappedResult(w->hDir, &ov, &bytes, FALSE) || bytes == 0)
            continue;

        BYTE *ptr = (BYTE *)buf;
        for (;;)
        {
            FILE_NOTIFY_INFORMATION *fni = (FILE_NOTIFY_INFORMATION *)ptr;
            const char *ev_str = map_win_action(fni->Action);
            if (ev_str && g_hwnd)
            {
                char rel[512] = {0};
                int wchars = (int)(fni->FileNameLength / sizeof(wchar_t));
                WideCharToMultiByte(CP_UTF8, 0, fni->FileName, wchars, rel, sizeof(rel) - 1, NULL, NULL);

                fs_ui_msg_t *msg = malloc(sizeof(fs_ui_msg_t));
                if (msg)
                {
                    msg->watch_id = w->watch_id;
                    msg->event = ev_str;
                    snprintf(msg->path, sizeof(msg->path), "%s/%s", w->root_dir, rel);
                    for (char *p = msg->path; *p; p++) {
                        if (*p == '\\') *p = '/';
                    }
                    if (!PostMessageW(g_hwnd, WM_FS_EVENT, 0, (LPARAM)msg)) free(msg);
                }
            }
            if (fni->NextEntryOffset == 0) break;
            ptr += fni->NextEntryOffset;
        }
    }

    CloseHandle(hDataEvent);
    return 0;
}

bool win32_fs_handle_message(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    (void)wParam;
    if (uMsg != WM_FS_EVENT) return false;

    fs_ui_msg_t *msg = (fs_ui_msg_t *)lParam;
    if (msg)
    {
        fs_on_watch_event(msg->watch_id, msg->path, msg->event);
        free(msg);
    }
    return true;
}

int platform_fs_watch(const char *path, bool recursive)
{
    int slot = -1;
    for (int i = 0; i < MAX_WIN_WATCHES; i++)
    {
        if (g_watchers[i].watch_id == 0) { slot = i; break; }
    }
    if (slot == -1 || !path) return -1;

    wchar_t path_w[MAX_PATH] = {0};
    MultiByteToWideChar(CP_UTF8, 0, path, -1, path_w, MAX_PATH - 1);

    HANDLE hDir = CreateFileW(path_w, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);

    if (hDir == INVALID_HANDLE_VALUE) return -1;

    HANDLE hStop = CreateEventW(NULL, TRUE, FALSE, NULL);

    if (!hStop) { CloseHandle(hDir); return -1; }

    win32_watcher_t *w = &g_watchers[slot];
    w->watch_id = slot + 1;
    w->hDir = hDir;
    w->hStopEvent = hStop;
    w->recursive = recursive;
    snprintf(w->root_dir, sizeof(w->root_dir), "%s", path);
    size_t rlen = strlen(w->root_dir);

    while (rlen > 1 && (w->root_dir[rlen - 1] == '/' || w->root_dir[rlen - 1] == '\\'))
        w->root_dir[--rlen] = '\0';

    w->hThread = CreateThread(NULL, 0, watch_thread_proc, w, 0, NULL);
    if (!w->hThread)
    {
        CloseHandle(hStop);
        CloseHandle(hDir);
        w->watch_id = 0;
        return -1;
    }
    return w->watch_id;
}

bool platform_fs_unwatch(int watch_id)
{
    if (watch_id <= 0) return false;
    for (int i = 0; i < MAX_WIN_WATCHES; i++)
    {
        if (g_watchers[i].watch_id == watch_id)
        {
            win32_watcher_t *w = &g_watchers[i];
            SetEvent(w->hStopEvent);
            WaitForSingleObject(w->hThread, 2000);
            CloseHandle(w->hThread);
            CloseHandle(w->hStopEvent);
            CloseHandle(w->hDir);
            w->watch_id = 0;
            return true;
        }
    }
    return false;
}

void platform_fs_watch_cleanup_all(void)
{
    for (int i = 0; i < MAX_WIN_WATCHES; i++)
    {
        if (g_watchers[i].watch_id != 0) platform_fs_unwatch(g_watchers[i].watch_id);
    }
}

char* platform_path_get_special(const char *name)
{
    char buf[MAX_PATH];

    if (_stricmp(name, "home") == 0 || _stricmp(name, "user") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PROFILE, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "appdata") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_APPDATA, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "localappdata") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "desktop") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "documents") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_PERSONAL, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "pictures") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_MYPICTURES, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "videos") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_MYVIDEO, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "music") == 0)
    {
        if (SUCCEEDED(SHGetFolderPathA(NULL, CSIDL_MYMUSIC, NULL, 0, buf))) return _strdup(buf);
    }
    else if (_stricmp(name, "temp") == 0 || _stricmp(name, "tmp") == 0)
    {
        if (GetTempPathA(sizeof(buf), buf))
        {
            size_t l = strlen(buf);
            if (l > 1 && (buf[l - 1] == '\\' || buf[l - 1] == '/')) buf[l - 1] = '\0';
            return _strdup(buf);
        }
    }
    else if (_stricmp(name, "downloads") == 0)
    {
        static const GUID FOLDERID_Downloads_Local = { 0x374de290, 0x123f, 0x4565, { 0x91, 0x64, 0x39, 0xc4, 0x92, 0x5e, 0x46, 0x7b } };
        PWSTR wpath = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads_Local, 0, NULL, &wpath)))
        {
            int len = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, NULL, 0, NULL, NULL);
            if (len > 0)
            {
                char *res = malloc(len);
                if (res) WideCharToMultiByte(CP_UTF8, 0, wpath, -1, res, len, NULL, NULL);
                CoTaskMemFree(wpath);
                return res;
            }
            CoTaskMemFree(wpath);
        }
    }

    return NULL;
}

char* platform_fs_get_drives(void)
{
    DWORD mask = GetLogicalDrives();
    static char json[4096];

    int p = sprintf(json, "[");
    bool first = true;

    for (int i = 0; i < 26; i++)
    {
        if (mask & (1 << i))
        {
            char root[4] = { (char)('A' + i), ':', '\\', '\0' };
            UINT dtype = GetDriveTypeA(root);
            const char *type_str = "unknown";
            if (dtype == DRIVE_FIXED)          type_str = "fixed";
            else if (dtype == DRIVE_REMOVABLE) type_str = "removable";
            else if (dtype == DRIVE_REMOTE)    type_str = "remote";
            else if (dtype == DRIVE_CDROM)     type_str = "cdrom";
            else if (dtype == DRIVE_RAMDISK)   type_str = "ramdisk";

            ULARGE_INTEGER free_bytes, total_bytes;
            unsigned long long total = 0, free_b = 0;
            if (GetDiskFreeSpaceExA(root, &free_bytes, &total_bytes, NULL))
            {
                total = total_bytes.QuadPart;
                free_b = free_bytes.QuadPart;
            }

            if (!first) json[p++] = ',';
            first = false;

            p += sprintf(json + p, "{\"mount\":\"%c:/\",\"type\":\"%s\",\"total\":%llu,\"free\":%llu}",
                         'A' + i, type_str, total, free_b);
        }
    }

    json[p++] = ']';
    json[p] = '\0';
    return json;
}

