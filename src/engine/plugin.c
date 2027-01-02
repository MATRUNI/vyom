#if !defined(_WIN32) && !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
  #define _POSIX_C_SOURCE 200809L
#endif
#include "app.h"
#include "vyom_plugin.h"
#include "ipc.h"
#include "scope.h"
#include "worker.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
  typedef HMODULE plugin_handle_t;
#else
  #include <dlfcn.h>
  #include <unistd.h>
  #ifdef __APPLE__
    #include <mach-o/dyld.h>
  #endif
  typedef void *plugin_handle_t;
#endif

#define VYOM_MAX_PLUGINS 32

typedef struct {
    plugin_handle_t        handle;
    vyom_plugin_shutdown_fn shutdown_fn;
} loaded_plugin_t;

static loaded_plugin_t g_plugins[VYOM_MAX_PLUGINS];
static int             g_plugin_count = 0;

static const vyom_host_api_t g_host_api = {
    .api_version    = VYOM_PLUGIN_API_VERSION,
    .bind_command   = app_bind_command,
    .reply_send     = ipc_reply_send,
    .reply_error    = ipc_reply_error,
    .reply_retain   = ipc_reply_retain,
    .reply_release  = ipc_reply_release,
    .dispatch_main  = platform_dispatch_main,
    .emit_event     = app_emit,
    .worker_submit  = worker_submit,
    .scope_allow_fs = scope_allow_fs,
};

static bool is_safe_plugin_name(const char *name)
{
    if (!name || !*name) return false;
    if (strstr(name, "..")) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; p++)
    {
        if (!isalnum(*p) && *p != '_' && *p != '-' && *p != '.') return false;
    }
    return true;
}

static void get_exe_dir(char *out, size_t cap)
{
    out[0] = '\0';
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, out, (DWORD)cap);
    if (n == 0 || n >= cap) { out[0] = '\0'; return; }
    char *slash = strrchr(out, '\\');
    char *fslash = strrchr(out, '/');
    if (fslash && (!slash || fslash > slash)) slash = fslash;
    if (slash) *slash = '\0';
#elif defined(__APPLE__)
    uint32_t sz = (uint32_t)cap;
    if (_NSGetExecutablePath(out, &sz) != 0) { out[0] = '\0'; return; }
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
#elif defined(__ANDROID__)
    (void)cap;
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0) { out[0] = '\0'; return; }
    out[n] = '\0';
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
#endif
}

bool plugin_load_path(const char *path)
{
    if (!path || !*path || g_plugin_count >= VYOM_MAX_PLUGINS) return false;

#ifdef _WIN32
    wchar_t wpath[1024] = {0};
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1023);
    HMODULE h = LoadLibraryW(wpath);
    if (!h) return false;
    vyom_plugin_init_fn init_fn = (vyom_plugin_init_fn)(void *)GetProcAddress(h, "vyom_plugin_init");
    if (!init_fn || !init_fn(&g_host_api))
    {
        FreeLibrary(h);
        return false;
    }
    vyom_plugin_shutdown_fn shut_fn = (vyom_plugin_shutdown_fn)(void *)GetProcAddress(h, "vyom_plugin_shutdown");
    g_plugins[g_plugin_count++] = (loaded_plugin_t){ h, shut_fn };
    return true;
#else
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) return false;
    vyom_plugin_init_fn init_fn = (vyom_plugin_init_fn)dlsym(h, "vyom_plugin_init");
    if (!init_fn || !init_fn(&g_host_api))
    {
        dlclose(h);
        return false;
    }
    vyom_plugin_shutdown_fn shut_fn = (vyom_plugin_shutdown_fn)dlsym(h, "vyom_plugin_shutdown");
    g_plugins[g_plugin_count++] = (loaded_plugin_t){ h, shut_fn };
    return true;
#endif
}

void plugin_init(const app_config_t *config)
{
    if (!config || !config->plugins || !*config->plugins) return;

    char exe_dir[1024];
    get_exe_dir(exe_dir, sizeof(exe_dir));

    char list_buf[1024];
    snprintf(list_buf, sizeof(list_buf), "%s", config->plugins);

    char *tok = list_buf;
    while (tok && *tok)
    {
        char *comma = strchr(tok, ',');
        if (comma) *comma = '\0';

        while (*tok == ' ' || *tok == '\t') tok++;
        size_t len = strlen(tok);
        while (len > 0 && (tok[len - 1] == ' ' || tok[len - 1] == '\t')) tok[--len] = '\0';

        if (is_safe_plugin_name(tok))
        {
            char path[2064];
#ifdef __ANDROID__
            snprintf(path, sizeof(path), "libvyom_%s.so", tok);
#elif defined(_WIN32)
            if (exe_dir[0]) snprintf(path, sizeof(path), "%s\\plugins\\%s.dll", exe_dir, tok);
            else snprintf(path, sizeof(path), "plugins\\%s.dll", tok);
#elif defined(__APPLE__)
            if (exe_dir[0]) snprintf(path, sizeof(path), "%s/plugins/%s.dylib", exe_dir, tok);
            else snprintf(path, sizeof(path), "plugins/%s.dylib", tok);
#else
            if (exe_dir[0]) snprintf(path, sizeof(path), "%s/plugins/%s.so", exe_dir, tok);
            else snprintf(path, sizeof(path), "plugins/%s.so", tok);
#endif
            if (!plugin_load_path(path))
                fprintf(stderr, "[vyom] Failed to load plugin '%s' (%s)\n", tok, path);
        }

        tok = comma ? (comma + 1) : NULL;
    }
}

void plugin_shutdown(void)
{
    for (int i = g_plugin_count - 1; i >= 0; i--)
    {
        if (g_plugins[i].shutdown_fn) g_plugins[i].shutdown_fn();
#ifdef _WIN32
        if (g_plugins[i].handle) FreeLibrary(g_plugins[i].handle);
#else
        if (g_plugins[i].handle) dlclose(g_plugins[i].handle);
#endif
    }
    g_plugin_count = 0;
}
