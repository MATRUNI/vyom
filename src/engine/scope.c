#define _POSIX_C_SOURCE 200809L
#include "scope.h"
#include "hash.h"
#include "platform.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifndef PATH_MAX
  #define PATH_MAX 4096
#endif

#ifdef _WIN32
  #include <windows.h>
  #define VYOM_PATH_SEP_CMP(a, b, n) (_strnicmp((a), (b), (n)) == 0)
  #define VYOM_STR_EQ(a, b)          (_stricmp((a), (b)) == 0)
#elif defined(__APPLE__)
  #include <strings.h>
  #define VYOM_PATH_SEP_CMP(a, b, n) (strncasecmp((a), (b), (n)) == 0)
  #define VYOM_STR_EQ(a, b)          (strcasecmp((a), (b)) == 0)
#else
  #define VYOM_PATH_SEP_CMP(a, b, n) (strncmp((a), (b), (n)) == 0)
  #define VYOM_STR_EQ(a, b)          (strcmp((a), (b)) == 0)
#endif

#define MAX_STATIC_SCOPES  24
#define MAX_DIALOG_SCOPES  64
#define MAX_PROC_ALLOW     32

typedef struct {
    char         root[512];
    uint16_t     len;
    scope_perm_t mode;
    bool         is_file;
} scope_fs_entry_t;

static scope_fs_entry_t g_static_scopes[MAX_STATIC_SCOPES];
static size_t           g_static_count = 0;

static scope_fs_entry_t g_dialog_scopes[MAX_DIALOG_SCOPES];
static size_t           g_dialog_count = 0;
static size_t           g_dialog_next  = 0;

static bool             g_fs_unrestricted = false;
static bool             g_process_enabled = false;
static bool             g_proc_has_allowlist = false;
static uint32_t         g_proc_hashes[MAX_PROC_ALLOW];
static char             g_proc_names[MAX_PROC_ALLOW][64];
static size_t           g_proc_count = 0;

static void normalize_slashes(char *p)
{
    for (char *q = p; *q; q++)
        if (*q == '\\') *q = '/';
    size_t n = strlen(p);
    while (n > 1 && p[n - 1] == '/') {
        if (n == 3 && p[1] == ':') break; // keep "C:/"
        p[--n] = '\0';
    }
}

static bool has_dotdot_segment(const char *p)
{
    const char *s = p;
    while (*s) {
        if (s[0] == '.' && s[1] == '.' && (s[2] == '\0' || s[2] == '/' || s[2] == '\\'))
            return true;
        while (*s && *s != '/' && *s != '\\') s++;
        while (*s == '/' || *s == '\\') s++;
    }
    return false;
}

static bool canonicalize_path(const char *raw, char *out, size_t cap)
{
    if (!raw || !*raw || cap < 8) return false;

#ifdef _WIN32
    // Reject \\?\ , \\.\ , UNC \\server\... , and drive-relative C:foo
    if ((raw[0] == '\\' && raw[1] == '\\') || (raw[0] == '/' && raw[1] == '/'))
        return false;
    if (isalpha((unsigned char)raw[0]) && raw[1] == ':' &&
        raw[2] != '\\' && raw[2] != '/')
        return false;
#endif

    char work[1024];
    snprintf(work, sizeof(work), "%s", raw);
    normalize_slashes(work);
    if (has_dotdot_segment(work)) return false;

#ifdef _WIN32
    wchar_t w_in[1024], w_full[1024];
    if (MultiByteToWideChar(CP_UTF8, 0, work, -1, w_in, 1024) <= 0) return false;
    if (!_wfullpath(w_full, w_in, 1024)) return false;

    HANDLE h = CreateFileW(w_full, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        wchar_t w_final[1024];
        DWORD n = GetFinalPathNameByHandleW(h, w_final, 1024, FILE_NAME_NORMALIZED);
        CloseHandle(h);
        if (n > 0 && n < 1024) {
            const wchar_t *src = (wcsncmp(w_final, L"\\\\?\\", 4) == 0) ? w_final + 4 : w_final;
            if (WideCharToMultiByte(CP_UTF8, 0, src, -1, out, (int)cap, NULL, NULL) <= 0)
                return false;
            normalize_slashes(out);
            return true;
        }
    }
    if (WideCharToMultiByte(CP_UTF8, 0, w_full, -1, out, (int)cap, NULL, NULL) <= 0)
        return false;
    normalize_slashes(out);
    return true;
#else
    char resolved[PATH_MAX];
    if (realpath(work, resolved)) {
        size_t rlen = strlen(resolved);
        if (rlen >= cap) return false;
        memcpy(out, resolved, rlen + 1);
        normalize_slashes(out);
        return true;
    }

    // Ancestor walk for non-existent targets (e.g. fs.createFile / writeText)
    char probe[1024];
    snprintf(probe, sizeof(probe), "%s", work);
    for (;;) {
        char *slash = strrchr(probe, '/');
        if (!slash) {
            // Relative path without slash -> resolve "."
            if (!realpath(".", resolved)) return false;
            size_t rlen = strlen(resolved);
            size_t wlen = strlen(work);
            if (rlen + 1 + wlen >= cap) return false;
            memcpy(out, resolved, rlen);
            out[rlen] = '/';
            memcpy(out + rlen + 1, work, wlen + 1);
            normalize_slashes(out);
            return true;
        }
        if (slash == probe) {
            size_t wlen = strlen(work);
            if (wlen >= cap) return false;
            memcpy(out, work, wlen + 1);
            normalize_slashes(out);
            return true;
        }
        *slash = '\0';
        if (realpath(probe, resolved)) {
            const char *tail = work + (slash - probe);
            size_t rlen = strlen(resolved);
            size_t tlen = strlen(tail);
            if (rlen + tlen >= cap) return false;
            memcpy(out, resolved, rlen);
            memcpy(out + rlen, tail, tlen + 1);
            normalize_slashes(out);
            return true;
        }
    }
#endif
}

static bool is_hard_blocked(const char *canon)
{
    const char *base = strrchr(canon, '/');
    base = base ? base + 1 : canon;

    char clean[256];
    snprintf(clean, sizeof(clean), "%s", base);
    char *colon = strchr(clean, ':'); // strip Windows NTFS ADS suffix (vault.vyom::$DATA)
    if (colon) *colon = '\0';
#ifdef _WIN32
    size_t clen = strlen(clean);
    while (clen > 0 && (clean[clen - 1] == '.' || clean[clen - 1] == ' '))
        clean[--clen] = '\0';
#endif

    if (VYOM_STR_EQ(clean, "vault.vyom") ||VYOM_STR_EQ(clean, "vault.vyom.tmp") || VYOM_STR_EQ(clean, "vyom.conf"))
        return true;

    return false;
}

static void add_scope_entry(scope_fs_entry_t *arr, size_t *count, size_t cap, const char *raw_path, scope_perm_t mode, bool is_file)
{
    if (!raw_path || !*raw_path || mode == SCOPE_DENY || *count >= cap) return;
    char canon[512];
    if (!canonicalize_path(raw_path, canon, sizeof(canon))) return;

    for (size_t i = 0; i < *count; i++) {
        if (VYOM_STR_EQ(arr[i].root, canon) && arr[i].is_file == is_file) {
            if (mode > arr[i].mode) arr[i].mode = mode;
            return;
        }
    }
    scope_fs_entry_t *e = &arr[*count];
    snprintf(e->root, sizeof(e->root), "%s", canon);
    e->len = (uint16_t)strlen(e->root);
    e->mode = mode;
    e->is_file = is_file;
    (*count)++;
}

static void add_special_scope(const char *name, scope_perm_t mode)
{
    if (mode == SCOPE_DENY) return;
    char *p = platform_path_get_special(name);
    if (p) {
        add_scope_entry(g_static_scopes, &g_static_count, MAX_STATIC_SCOPES, p, mode, false);
        free(p);
    }
}

void scope_init(const app_config_t *config)
{
    scope_shutdown();

    const char *app_id = (config && config->app_id && *config->app_id) ? config->app_id : "com.vyom.app";
    char *base = platform_path_get_special("localappdata");
    if (!base) base = platform_path_get_special("appdata");
    if (base) {
        char app_dir[512];
        snprintf(app_dir, sizeof(app_dir), "%s/%s", base, app_id);
        add_scope_entry(g_static_scopes, &g_static_count, MAX_STATIC_SCOPES, app_dir, SCOPE_READWRITE, false);
        free(base);
    }

    if (!config || !config->permissions) return;
    const permissions_config_t *p = config->permissions;

    add_special_scope("documents", p->fs_documents);
    add_special_scope("downloads", p->fs_downloads);
    add_special_scope("desktop",   p->fs_desktop);
    add_special_scope("pictures",  p->fs_pictures);
    add_special_scope("videos",    p->fs_videos);
    add_special_scope("music",     p->fs_music);
    add_special_scope("temp",      p->fs_temp);
    add_special_scope("home",      p->fs_home);

    if (p->fs_allow && *p->fs_allow) {
        char buf[2048];
        snprintf(buf, sizeof(buf), "%s", p->fs_allow);
        char *tok = buf;
        while (tok && *tok) {
            char *comma = strchr(tok, ',');
            if (comma) *comma = '\0';
            while (*tok == ' ' || *tok == '\t') tok++;
            size_t tlen = strlen(tok);
            while (tlen > 0 && (tok[tlen - 1] == ' ' || tok[tlen - 1] == '\t')) tok[--tlen] = '\0';
            if (strcmp(tok, "*") == 0) g_fs_unrestricted = true;
            else if (*tok) add_scope_entry(g_static_scopes, &g_static_count, MAX_STATIC_SCOPES, tok, SCOPE_READWRITE, false);
            tok = comma ? comma + 1 : NULL;
        }
    }

    g_process_enabled = p->process;
    g_proc_has_allowlist = (p->process_allow != NULL);
    if (p->process_allow && *p->process_allow) {
        char buf[1024];
        snprintf(buf, sizeof(buf), "%s", p->process_allow);
        char *tok = buf;
        while (tok && *tok && g_proc_count < MAX_PROC_ALLOW) {
            char *comma = strchr(tok, ',');
            if (comma) *comma = '\0';
            while (*tok == ' ' || *tok == '\t') tok++;
            size_t tlen = strlen(tok);
            while (tlen > 0 && (tok[tlen - 1] == ' ' || tok[tlen - 1] == '\t')) tok[--tlen] = '\0';
            if (*tok && tlen < sizeof(g_proc_names[0])) {
                char lower[64];
                memcpy(lower, tok, tlen + 1);
                memcpy(g_proc_names[g_proc_count], tok, tlen + 1);
#ifdef _WIN32
                for (char *c = lower; *c; c++) *c = (char)tolower((unsigned char)*c);
#endif
                g_proc_hashes[g_proc_count] = wyhash32(lower);
                g_proc_count++;
            }
            tok = comma ? comma + 1 : NULL;
        }
    }
}

void scope_shutdown(void)
{
    g_static_count = 0;
    g_dialog_count = 0;
    g_dialog_next  = 0;
    g_fs_unrestricted = false;
    g_process_enabled = false;
    g_proc_has_allowlist = false;
    g_proc_count = 0;
}

static bool match_entries(const scope_fs_entry_t *arr, size_t count, const char *canon, size_t canon_len, bool write)
{
    scope_perm_t req = write ? SCOPE_READWRITE : SCOPE_READONLY;
    for (size_t i = 0; i < count; i++) {
        const scope_fs_entry_t *e = &arr[i];
        if (e->mode < req) continue;
        if (e->is_file) {
            if (canon_len == e->len && VYOM_PATH_SEP_CMP(canon, e->root, e->len))
                return true;
        } else if (canon_len >= e->len && VYOM_PATH_SEP_CMP(canon, e->root, e->len)) {
            char next = canon[e->len];
            if (next == '\0' || next == '/' ||
                (e->len == 1 && e->root[0] == '/') ||
                (e->len == 3 && e->root[1] == ':' && e->root[2] == '/'))
                return true;
        }
    }
    return false;
}

bool scope_allow_fs(const char *path, bool write)
{
    char canon[512];
    if (!canonicalize_path(path, canon, sizeof(canon))) return false;
    if (is_hard_blocked(canon)) return false;
    if (g_fs_unrestricted) return true;

    size_t len = strlen(canon);
    return match_entries(g_static_scopes, g_static_count, canon, len, write) ||
           match_entries(g_dialog_scopes, g_dialog_count, canon, len, write);
}

void scope_grant_dialog_path(const char *path, bool allow_write, bool is_dir)
{
    if (!path || !*path) return;
    char canon[512];
    if (!canonicalize_path(path, canon, sizeof(canon))) return;
    if (is_hard_blocked(canon)) return;

    scope_perm_t mode = allow_write ? SCOPE_READWRITE : SCOPE_READONLY;
    bool is_file = !is_dir;
    if (g_dialog_count < MAX_DIALOG_SCOPES) {
        add_scope_entry(g_dialog_scopes, &g_dialog_count, MAX_DIALOG_SCOPES, canon, mode, is_file);
    } else {
        g_dialog_scopes[g_dialog_next].len = (uint16_t)strlen(canon);
        snprintf(g_dialog_scopes[g_dialog_next].root, 512, "%s", canon);
        g_dialog_scopes[g_dialog_next].mode = mode;
        g_dialog_scopes[g_dialog_next].is_file = is_file;
        g_dialog_next = (g_dialog_next + 1) % MAX_DIALOG_SCOPES;
    }
}

bool scope_allow_process(const char *cmd)
{
    if (!g_process_enabled || !cmd || !*cmd) return false;
    if (!g_proc_has_allowlist) return true;
    if (g_proc_count == 0) return false;

    const char *base = cmd;
    bool has_sep = false;
    for (const char *p = cmd; *p; p++) {
        if (*p == '/' || *p == '\\') { base = p + 1; has_sep = true; }
    }
    if (has_sep) {
        bool trusted_dir = ((base == cmd + 5  && strncmp(cmd, "/bin/", 5) == 0) ||
                            (base == cmd + 9  && strncmp(cmd, "/usr/bin/", 9) == 0) ||
                            (base == cmd + 15 && strncmp(cmd, "/usr/local/bin/", 15) == 0));
        if (!trusted_dir) return false;
    }

    char lower[64];
    snprintf(lower, sizeof(lower), "%s", base);
#ifdef _WIN32
    for (char *c = lower; *c; c++) *c = (char)tolower((unsigned char)*c);
#endif
    uint32_t h = wyhash32(lower);
    for (size_t i = 0; i < g_proc_count; i++) {
        if (g_proc_hashes[i] == h && VYOM_STR_EQ(g_proc_names[i], base))
            return true;
    }
    return false;
}
