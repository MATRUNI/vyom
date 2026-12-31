#include "internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <shobjidl.h>
#include <shlobj.h>
#include "webview2_lite.h"
#include "bridge.h"

typedef HRESULT (STDMETHODCALLTYPE *CreateWebViewEnvironmentWithOptionsInternalFn)(
    BOOLEAN unknown1,
    int runtime_type,
    PCWSTR user_data_dir,
    IUnknown *options,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *handler
);

static HMODULE find_and_load_webview2_runtime(void)
{
    const wchar_t *subkeys[] = {
        L"Software\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
        L"Software\\WOW6432Node\\Microsoft\\EdgeUpdate\\ClientState\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
        L"Software\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
        L"Software\\WOW6432Node\\Microsoft\\EdgeUpdate\\Clients\\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
    };
    HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };

    wchar_t runtime_dir[MAX_PATH];

    for (size_t r = 0; r < 2; r++) {
        for (size_t s = 0; s < sizeof(subkeys)/sizeof(subkeys[0]); s++) {
            HKEY hKey;
            if (RegOpenKeyExW(roots[r], subkeys[s], 0, KEY_READ | KEY_WOW64_32KEY, &hKey) == ERROR_SUCCESS) {
                DWORD size = sizeof(runtime_dir);
                if (RegQueryValueExW(hKey, L"EBWebView", NULL, NULL, (LPBYTE)runtime_dir, &size) == ERROR_SUCCESS ||
                    RegQueryValueExW(hKey, L"location", NULL, NULL, (LPBYTE)runtime_dir, &size) == ERROR_SUCCESS) {
                    RegCloseKey(hKey);

                    wchar_t dll_path[MAX_PATH];
                    wcsncpy(dll_path, runtime_dir, MAX_PATH - 1);
#if defined(_WIN64) || defined(__x86_64__)
                    wcsncat(dll_path, L"\\EBWebView\\x64\\EmbeddedBrowserWebView.dll", MAX_PATH - wcslen(dll_path) - 1);
#else
                    wcsncat(dll_path, L"\\EBWebView\\x86\\EmbeddedBrowserWebView.dll", MAX_PATH - wcslen(dll_path) - 1);
#endif
                    HMODULE hMod = LoadLibraryExW(dll_path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
                    if (hMod) return hMod;
                } else {
                    RegCloseKey(hKey);
                }
            }
        }
    }
    return NULL;
}

static ICoreWebView2Controller *g_controller = NULL;
static ICoreWebView2 *g_webview = NULL;
HWND g_hwnd = NULL;
int g_min_width = 0;
int g_min_height = 0;
int g_max_width = 0;
int g_max_height = 0;
static const app_config_t *g_config = NULL;

static HRESULT STDMETHODCALLTYPE dummy_QueryInterface(void *This, REFIID riid, void **ppv) {
    (void)This; (void)riid;
    *ppv = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE dummy_AddRef(void *This) {
    (void)This; return 1;
}

static ULONG STDMETHODCALLTYPE dummy_Release(void *This) {
    (void)This; return 1;
}

static bool is_external_url_w(const wchar_t *uri)
{
    if (!uri) return false;
    if (wcsncmp(uri, L"https://app.localhost/", 22) == 0) return false;
    if (wcsncmp(uri, L"app://", 6) == 0) return false;
    if (wcsncmp(uri, L"http://localhost", 16) == 0 || wcsncmp(uri, L"http://127.0.0.1", 16) == 0) return false;
    return wcsncmp(uri, L"https://", 8) == 0 || wcsncmp(uri, L"http://", 7) == 0 || wcsncmp(uri, L"mailto:", 7) == 0;
}

bool platform_shell_open_external(const char *url)
{
    if (!url || !*url) return false;
    wchar_t w_url[2048];
    if (MultiByteToWideChar(CP_UTF8, 0, url, -1, w_url, 2048) <= 0)
        return false;
    HINSTANCE res = ShellExecuteW(NULL, L"open", w_url, NULL, NULL, SW_SHOWNORMAL);
    return (INT_PTR)res > 32;
}

static HRESULT STDMETHODCALLTYPE OnNavigationStarting(ICoreWebView2NavigationStartingEventHandler *This, ICoreWebView2 *sender, ICoreWebView2NavigationStartingEventArgs *args)
{
    (void)This;
    LPWSTR uri_w = NULL;
    args->lpVtbl->get_Uri(args, &uri_w);
    if (!uri_w) return S_OK;

    const wchar_t *prefix = L"https://app.localhost/";
    size_t prefix_len = wcslen(prefix);

    if (wcsncmp(uri_w, prefix, prefix_len) == 0)
    {
        const wchar_t *rel_path = uri_w + prefix_len;

        if (*rel_path != L'\0' && wcscmp(rel_path, L"index.html") != 0 && !wcsstr(rel_path, L"__route="))
        {
            wchar_t clean_rel[MAX_PATH] = {0};
            wcsncpy(clean_rel, rel_path, MAX_PATH - 1);
            wchar_t *q = wcschr(clean_rel, L'?');
            if (q) *q = L'\0';
            wchar_t *h = wcschr(clean_rel, L'#');
            if (h) *h = L'\0';

            const wchar_t *dot = wcsrchr(clean_rel, L'.');
            if (!dot)
            {
                wchar_t disk_path[MAX_PATH];
                GetFullPathNameW(L"dist", MAX_PATH, disk_path, NULL);
                wcscat(disk_path, L"\\");

                wchar_t disk_rel[MAX_PATH] = {0};
                wcsncpy(disk_rel, clean_rel, MAX_PATH - 1);
                for (wchar_t *p = disk_rel; *p; p++) {
                    if (*p == L'/') *p = L'\\';
                }
                wcscat(disk_path, disk_rel);

                DWORD attrs = GetFileAttributesW(disk_path);
                BOOL exists = (attrs != INVALID_FILE_ATTRIBUTES);

                if (!exists)
                {
                    args->lpVtbl->put_Cancel(args, TRUE);
                    wchar_t fallback[2048];
                    swprintf(fallback, 2048, L"https://app.localhost/index.html?__route=/%ls", clean_rel);
                    sender->lpVtbl->Navigate(sender, fallback);
                }
            }
        }
    }
    else if (is_external_url_w(uri_w))
    {
        args->lpVtbl->put_Cancel(args, TRUE);
        ShellExecuteW(NULL, L"open", uri_w, NULL, NULL, SW_SHOWNORMAL);
    }

    CoTaskMemFree(uri_w);
    return S_OK;
}

static ICoreWebView2NavigationStartingEventHandlerVtbl NavStartingHandlerVtbl = {
    .QueryInterface = (void*)dummy_QueryInterface,
    .AddRef         = (void*)dummy_AddRef,
    .Release        = (void*)dummy_Release,
    .Invoke         = OnNavigationStarting
};

static ICoreWebView2NavigationStartingEventHandler NavStartingHandler = {
    .lpVtbl = &NavStartingHandlerVtbl
};

static void add_webview_script(ICoreWebView2 *webview, const char *script)
{
    if (!webview || !script) return;
    int len = MultiByteToWideChar(CP_UTF8, 0, script, -1, NULL, 0);
    if (len <= 0) return;
    wchar_t *wide_script = malloc(len * sizeof(wchar_t));

    if (!wide_script) return;

    if (MultiByteToWideChar(CP_UTF8, 0, script, -1, wide_script, len) > 0)
        webview->lpVtbl->AddScriptToExecuteOnDocumentCreated(webview, wide_script, NULL);

    free(wide_script);
}

static HRESULT STDMETHODCALLTYPE OnControllerCreated(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *This, HRESULT result, ICoreWebView2Controller *controller)
{
    (void)This;
    if (FAILED(result) || !controller) return S_OK;

    g_controller = controller;
    controller->lpVtbl->AddRef(controller);

    controller->lpVtbl->get_CoreWebView2(controller, &g_webview);
    windows_ipc_init(g_webview);
    
    add_webview_script(g_webview,bridge_js);
    if (g_config && g_config->webview) 
    {
        if (g_config->webview->startup_script)
            add_webview_script(g_webview, g_config->webview->startup_script);

        if (g_config->webview->custom_css) 
        {
            const char *css = g_config->webview->custom_css;

            const char *js_template =
                "window.addEventListener('DOMContentLoaded', () => {"
                "  const style = document.createElement('style');"
                "  style.textContent = `%s`;"
                "  (document.head || document.documentElement).appendChild(style);"
                "});";

            int js_len = snprintf(NULL, 0, js_template, css) + 1;
            char *js_script = malloc(js_len);

            if (js_script) 
            {
                snprintf(js_script, js_len, js_template, css);
                add_webview_script(g_webview, js_script);
                free(js_script);
            }
        }
    }

    ICoreWebView2Settings *settings = NULL;
    g_webview->lpVtbl->get_Settings(g_webview, (void**)&settings);
    if (settings && g_config && g_config->webview)
    {
        settings->lpVtbl->put_AreDevToolsEnabled(settings, g_config->webview->developer_extras);
        settings->lpVtbl->put_AreDefaultContextMenusEnabled(settings, g_config->webview->enable_context_menu);
        settings->lpVtbl->put_IsScriptEnabled(settings, g_config->webview->javascript_enabled);
        settings->lpVtbl->Release(settings);
    }

    RECT bounds;
    GetClientRect(g_hwnd, &bounds);
    controller->lpVtbl->put_Bounds(controller, bounds);
    controller->lpVtbl->put_IsVisible(controller, TRUE);

    wchar_t dist_path[MAX_PATH];
    wchar_t dist_path_buf[MAX_PATH] = {0};
    const char *dist_src = (g_config && g_config->dist_dir && *g_config->dist_dir) ? g_config->dist_dir : "dist";
    MultiByteToWideChar(CP_UTF8, 0, dist_src, -1, dist_path_buf, MAX_PATH);
    GetFullPathNameW(dist_path_buf, MAX_PATH, dist_path, NULL);

    ICoreWebView2_3 *wv3 = NULL;
    g_webview->lpVtbl->QueryInterface(g_webview, &IID_ICoreWebView2_3, (void**)&wv3);
    if (wv3)
    {
        wv3->lpVtbl->SetVirtualHostNameToFolderMapping(wv3, L"app.localhost", dist_path, COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);
        wv3->lpVtbl->Release(wv3);
    }

    EventRegistrationToken nav_token;
    g_webview->lpVtbl->add_NavigationStarting(g_webview, &NavStartingHandler, &nav_token);
    wchar_t target_url[2048] = L"https://app.localhost/";
    if (g_config && g_config->webview && g_config->webview->url) {
        const char *u = g_config->webview->url;
        if (strncmp(u, "app://localhost/", 16) == 0) {
            char buf[2048];
            snprintf(buf, sizeof(buf), "https://app.localhost/%s", u + 16);
            MultiByteToWideChar(CP_UTF8, 0, buf, -1, target_url, 2048);
        } else {
            MultiByteToWideChar(CP_UTF8, 0, u, -1, target_url, 2048);
        }
    }
    g_webview->lpVtbl->Navigate(g_webview, target_url);

    return S_OK;
}

static ICoreWebView2CreateCoreWebView2ControllerCompletedHandlerVtbl ControllerHandlerVtbl = {
    .QueryInterface = (void*)dummy_QueryInterface,
    .AddRef = (void *)dummy_AddRef,
    .Release = (void *)dummy_Release,
    .Invoke = OnControllerCreated
};

static ICoreWebView2CreateCoreWebView2ControllerCompletedHandler ControllerHandler = {
    .lpVtbl = &ControllerHandlerVtbl
};

static HRESULT STDMETHODCALLTYPE OnEnvironmentCreated(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This, HRESULT result, ICoreWebView2Environment *env)
{
    (void)This;
    if (FAILED(result) || !env) return S_OK;

    env->lpVtbl->CreateCoreWebView2Controller(env, g_hwnd, &ControllerHandler);
    return S_OK;
}

static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandlerVtbl EnvHandlerVtbl = {
    .QueryInterface = (void*)dummy_QueryInterface,
    .AddRef         = (void*)dummy_AddRef,
    .Release        = (void*)dummy_Release,
    .Invoke         = OnEnvironmentCreated
};

static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler EnvHandler = {
    .lpVtbl = &EnvHandlerVtbl
};

#define VYOM_COPYDATA_MAGIC 0x56594F4Du

static void win32_emit_arg(const char *arg1)
{
    if (!arg1) arg1 = "";
    char json[2048];
    snprintf(json, sizeof(json), "{\"args\":[\"%s\"]}", arg1);
    app_emit("app:second-instance", json);

    if (g_config && g_config->protocol && *arg1)
    {
        size_t plen = strlen(g_config->protocol);
        if (strncmp(arg1, g_config->protocol, plen) == 0 &&
            strncmp(arg1 + plen, "://", 3) == 0)
        {
            snprintf(json, sizeof(json), "{\"url\":\"%s\"}", arg1);
            app_emit("app:deep-link", json);
        }
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (win32_tray_handle_message(hwnd, uMsg, wParam, lParam))
        return 0;
    if (win32_process_handle_message(uMsg, wParam, lParam))
        return 0;
    if (win32_fs_handle_message(uMsg, wParam, lParam))
        return 0;
    switch (uMsg)
    {
        case WM_VYOM_DISPATCH:
        {
            void (*fn)(void *) = (void (*)(void *))wParam;
            if (fn) fn((void *)lParam);
            return 0;
        }
        case WM_COPYDATA:
        {
            COPYDATASTRUCT *cds = (COPYDATASTRUCT *)lParam;
            if (cds && cds->dwData == VYOM_COPYDATA_MAGIC)
            {
                if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
                win32_emit_arg((const char *)cds->lpData);
                return TRUE;
            }
            break;
        }
        case WM_DESTROY:
            win32_tray_cleanup();
            if (g_controller != NULL)
                g_controller->lpVtbl->Close(g_controller);
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (g_controller != NULL)
            {
                RECT bounds;
                GetClientRect(hwnd, &bounds);
                g_controller->lpVtbl->put_Bounds(g_controller, bounds);
            }
            return 0;
        case WM_GETMINMAXINFO:
        {
            MINMAXINFO *mmi = (MINMAXINFO *)lParam;
            int min_w = g_min_width  ? g_min_width  : (g_config && g_config->window ? g_config->window->min_width : 0);
            int min_h = g_min_height ? g_min_height : (g_config && g_config->window ? g_config->window->min_height : 0);
            int max_w = g_max_width  ? g_max_width  : (g_config && g_config->window ? g_config->window->max_width : 0);
            int max_h = g_max_height ? g_max_height : (g_config && g_config->window ? g_config->window->max_height : 0);

            if (min_w) mmi->ptMinTrackSize.x = min_w;
            if (min_h) mmi->ptMinTrackSize.y = min_h;
            if (max_w) mmi->ptMaxTrackSize.x = max_w;
            if (max_h) mmi->ptMaxTrackSize.y = max_h;
            return 0;
        }
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static void register_win32_protocol(const app_config_t *config, const wchar_t *title_w)
{
    if (!config || !config->protocol || !*config->protocol) return;

    wchar_t exe_w[MAX_PATH] = {0};
    if (GetModuleFileNameW(NULL, exe_w, MAX_PATH) == 0) return;

    wchar_t proto_w[64] = {0};
    MultiByteToWideChar(CP_UTF8, 0, config->protocol, -1, proto_w, 64);

    wchar_t key_path[128];
    _snwprintf(key_path, 128, L"Software\\Classes\\%ls", proto_w);

    HKEY hKey = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key_path, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        wchar_t desc[300];
        _snwprintf(desc, 300, L"URL:%ls Protocol", title_w ? title_w : L"Vyom");
        RegSetValueExW(hKey, NULL, 0, REG_SZ, (const BYTE *)desc, (DWORD)((wcslen(desc) + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, L"URL Protocol", 0, REG_SZ, (const BYTE *)L"", sizeof(wchar_t));
        RegCloseKey(hKey);
    }

    wchar_t cmd_key[192];
    _snwprintf(cmd_key, 192, L"Software\\Classes\\%ls\\shell\\open\\command", proto_w);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, cmd_key, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        wchar_t cmd_val[MAX_PATH + 16];
        _snwprintf(cmd_val, MAX_PATH + 16, L"\"%ls\" \"%%1\"", exe_w);
        RegSetValueExW(hKey, NULL, 0, REG_SZ, (const BYTE *)cmd_val, (DWORD)((wcslen(cmd_val) + 1) * sizeof(wchar_t)));
        RegCloseKey(hKey);
    }
}

int platform_app_run(const app_config_t *config, int argc, char *argv[])
{
    HINSTANCE hInstance = GetModuleHandle(NULL);
    (void)argc;
    (void)argv;
    const char *app_id_src = (config && config->app_id && *config->app_id) ? config->app_id : "com.vyom.app";
    wchar_t app_id_w[256] = {0};
    MultiByteToWideChar(CP_UTF8, 0, app_id_src, -1, app_id_w, 256);
    SetCurrentProcessExplicitAppUserModelID(app_id_w);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WNDCLASSEXW wc = {0};
    g_config = config;

    wc.hInstance = hInstance;
    wc.cbSize = sizeof(WNDCLASSEXW);
    wchar_t title_w[256] = L"Vyom";
    const char *title_src = (config && config->window && config->window->title)
                            ? config->window->title
                            : ((config && config->app_name) ? config->app_name : NULL);
    if (title_src)
        MultiByteToWideChar(CP_UTF8, 0, title_src, -1, title_w, 256);

    if (config && config->protocol && *config->protocol)
        register_win32_protocol(config, title_w);

    wchar_t class_w[280] = {0};
    _snwprintf(class_w, 280, L"Vyom_%ls", app_id_w);

    HANDLE hMutex = NULL;
    if (config && (config->single_instance || config->protocol))
    {
        wchar_t mutex_w[280] = {0};
        _snwprintf(mutex_w, 280, L"Local\\Vyom_%ls", app_id_w);
        hMutex = CreateMutexW(NULL, TRUE, mutex_w);
        if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS)
        {
            HWND existing = FindWindowW(class_w, NULL);
            if (existing)
            {
                const char *arg1 = (argc > 1 && argv[1]) ? argv[1] : "";
                COPYDATASTRUCT cds = {
                    .dwData = VYOM_COPYDATA_MAGIC,
                    .cbData = (DWORD)(strlen(arg1) + 1),
                    .lpData = (PVOID)arg1
                };
                SendMessageW(existing, WM_COPYDATA, (WPARAM)NULL, (LPARAM)&cds);
            }
            CloseHandle(hMutex);
            return 0;
        }
    }

    wc.lpszClassName = class_w;
    wc.lpfnWndProc = WndProc;
    wc.hIcon   = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPEDWINDOW;
    if (!config->window->decorations)
        style = WS_POPUP;
    if (!config->window->resizable)
        style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;

    if (g_config && g_config->window && g_config->window->center_window)
    {
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        x = (GetSystemMetrics(SM_CXSCREEN) - g_config->window->width) / 2;
        y = (GetSystemMetrics(SM_CYSCREEN) - g_config->window->height) / 2;
    }

    HWND hwnd = CreateWindowExW( 0, class_w, title_w, style, x, y, config->window->width, config->window->height, NULL, NULL, hInstance, NULL);
    g_hwnd = hwnd;

    HMODULE hRuntime = find_and_load_webview2_runtime();
    if (hRuntime)
    {
        CreateWebViewEnvironmentWithOptionsInternalFn create_env =
            (CreateWebViewEnvironmentWithOptionsInternalFn)(void *)GetProcAddress(hRuntime, "CreateWebViewEnvironmentWithOptionsInternal");
        if (create_env)
        {
            wchar_t user_data[MAX_PATH] = {0};
            wchar_t local_app[MAX_PATH] = {0};
            wchar_t w_id[128] = {0};
            const char *app_id = (config->app_id && *config->app_id) ? config->app_id : "com.vyom.app";
            MultiByteToWideChar(CP_UTF8, 0, app_id, -1, w_id, 128);

            if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH) > 0)
            {
                _snwprintf(user_data, MAX_PATH, L"%ls\\%ls\\webview", local_app, w_id);
                SHCreateDirectoryExW(NULL, user_data, NULL);
            }
            create_env(TRUE, 0, user_data[0] ? user_data : NULL, NULL, &EnvHandler);
        }
    }

    if (config->window->fullscreen)
    {
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        MONITORINFO mi = { .cbSize = sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi))
        {
            SetWindowPos(hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        ShowWindow(hwnd, SW_SHOW);
    }
    else if (config->window->maximized)
        ShowWindow(hwnd, SW_MAXIMIZE);
    else
        ShowWindow(hwnd, SW_SHOW);

    UpdateWindow(hwnd);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (hMutex) CloseHandle(hMutex);
    return (int)msg.wParam;
}

void platform_app_emit(const char *event, const char *json_data)
{
    if (!g_webview || !event) return;

    const char *payload = (json_data && *json_data) ? json_data : "null";

    char script[4096];
    snprintf(script, sizeof(script), "window.vyom._emit(\"%s\", %s);", event, payload);

    wchar_t script_w[4096];
    MultiByteToWideChar(CP_UTF8, 0, script, -1, script_w, 4096);
    g_webview->lpVtbl->ExecuteScript(g_webview, script_w, NULL);
}
