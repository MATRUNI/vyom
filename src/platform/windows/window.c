#include "internal.h"
#include <stdio.h>
#include <string.h>

static bool g_is_fullscreen = false;
static LONG g_prev_style = 0;
static WINDOWPLACEMENT g_prev_placement = { sizeof(WINDOWPLACEMENT) };

void platform_window_minimize(void)
{
    if (g_hwnd) ShowWindow(g_hwnd, SW_MINIMIZE);
}

void platform_window_toggle_maximize(void)
{
    if (!g_hwnd) return;
    if (IsZoomed(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    else ShowWindow(g_hwnd, SW_MAXIMIZE);
}

void platform_window_close(void)
{
    if (g_hwnd) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}

void platform_window_start_drag(void)
{
    if (!g_hwnd) return;
    ReleaseCapture();
    SendMessageW(g_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
}

void platform_window_start_resize(const char *edge)
{
    if (!g_hwnd) return;
    WPARAM ht = HTBOTTOMRIGHT;
    if (edge)
    {
        if (strcmp(edge, "nw") == 0) ht = HTTOPLEFT;
        else if (strcmp(edge, "n") == 0) ht = HTTOP;
        else if (strcmp(edge, "ne") == 0) ht = HTTOPRIGHT;
        else if (strcmp(edge, "w") == 0) ht = HTLEFT;
        else if (strcmp(edge, "e") == 0) ht = HTRIGHT;
        else if (strcmp(edge, "sw") == 0) ht = HTBOTTOMLEFT;
        else if (strcmp(edge, "s") == 0) ht = HTBOTTOM;
    }
    ReleaseCapture();
    SendMessageW(g_hwnd, WM_NCLBUTTONDOWN, ht, 0);
}

void platform_window_set_size(int width, int height)
{
    if (!g_hwnd) return;
    if (IsZoomed(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    SetWindowPos(g_hwnd, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void platform_window_get_size(int *width, int *height)
{
    RECT rect;
    if (g_hwnd && GetWindowRect(g_hwnd, &rect))
    {
        *width = rect.right - rect.left;
        *height = rect.bottom - rect.top;
    }
    else
    {
        *width = 0;
        *height = 0;
    }
}

void platform_window_set_position(int x, int y)
{
    if (!g_hwnd) return;
    SetWindowPos(g_hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void platform_window_get_position(int *x, int *y)
{
    RECT rect;
    if (g_hwnd && GetWindowRect(g_hwnd, &rect))
    {
        *x = rect.left;
        *y = rect.top;
    }
    else
    {
        *x = 0;
        *y = 0;
    }
}

void platform_window_center(void)
{
    if (!g_hwnd) return;
    RECT rc;
    GetWindowRect(g_hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int screen_w = GetSystemMetrics(SM_CXSCREEN);
    int screen_h = GetSystemMetrics(SM_CYSCREEN);
    int x = (screen_w - w) / 2;
    int y = (screen_h - h) / 2;
    SetWindowPos(g_hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void platform_window_set_always_on_top(bool always_on_top)
{
    if (!g_hwnd) return;
    SetWindowPos(g_hwnd, always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void platform_window_set_resizable(bool resizable)
{
    if (!g_hwnd) return;
    LONG style = GetWindowLongW(g_hwnd, GWL_STYLE);
    if (resizable)
        style |= (WS_THICKFRAME | WS_MAXIMIZEBOX);
    else
        style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);

    SetWindowLongW(g_hwnd, GWL_STYLE, style);
    SetWindowPos(g_hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

void platform_window_set_min_size(int width, int height)
{
    g_min_width = width;
    g_min_height = height;
}

void platform_window_set_max_size(int width, int height)
{
    g_max_width = width;
    g_max_height = height;
}

void platform_window_set_title(const char *title)
{
    if (!g_hwnd || !title) return;
    wchar_t title_w[256] = {0};
    MultiByteToWideChar(CP_UTF8, 0, title, -1, title_w, 255);
    SetWindowTextW(g_hwnd, title_w);
}

bool platform_window_is_maximized(void)
{
    if (!g_hwnd) return false;
    return IsZoomed(g_hwnd) != 0;
}

bool platform_window_is_minimized(void)
{
    if (!g_hwnd) return false;
    return IsIconic(g_hwnd) != 0;
}

void platform_window_set_fullscreen(bool fullscreen)
{
    if (!g_hwnd || fullscreen == g_is_fullscreen) return;
    if (fullscreen)
    {
        g_prev_style = GetWindowLongW(g_hwnd, GWL_STYLE);
        g_prev_placement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(g_hwnd, &g_prev_placement);
        MONITORINFO mi = { sizeof(MONITORINFO) };
        if (GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi))
        {
            SetWindowLongW(g_hwnd, GWL_STYLE, g_prev_style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(
                g_hwnd, HWND_TOP,
                mi.rcMonitor.left, mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED
            );
            g_is_fullscreen = true;
        }
    }
    else
    {
        SetWindowLongW(g_hwnd, GWL_STYLE, g_prev_style);
        SetWindowPlacement(g_hwnd, &g_prev_placement);
        SetWindowPos(g_hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        g_is_fullscreen = false;
    }
}

bool platform_window_is_fullscreen(void)
{
    return g_is_fullscreen;
}

void platform_window_set_focus(void)
{
    if (!g_hwnd) return;
    if (IsIconic(g_hwnd)) ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);
}

void platform_window_request_user_attention(bool critical)
{
    if (!g_hwnd) return;
    FLASHWINFO fwi = {
        .cbSize = sizeof(FLASHWINFO),
        .hwnd = g_hwnd,
        .dwFlags = (DWORD)((critical ? FLASHW_ALL : FLASHW_TRAY) | FLASHW_TIMERNOFG),
        .uCount = 0,
        .dwTimeout = 0,
    };
    FlashWindowEx(&fwi);
}

typedef struct {
    char *buf;
    int pos;
    int max_len;
    int count;
} win_mon_ctx_t;

static BOOL CALLBACK enum_mon_cb(HMONITOR hMon, HDC hdc, LPRECT lprc, LPARAM lParam)
{
    (void)hdc; (void)lprc;
    win_mon_ctx_t *ctx = (win_mon_ctx_t *)lParam;
    MONITORINFOEXW mi = {0};
    mi.cbSize = sizeof(MONITORINFOEXW);
    if (!GetMonitorInfoW(hMon, (LPMONITORINFO)&mi)) return TRUE;

    char dev_utf8[64] = {0};
    WideCharToMultiByte(CP_UTF8, 0, mi.szDevice, -1, dev_utf8, sizeof(dev_utf8) - 1, NULL, NULL);
    char escaped[128] = {0};
    int ei = 0;
    for (int i = 0; dev_utf8[i] && ei < (int)sizeof(escaped) - 2; i++)
    {
        if (dev_utf8[i] == '\\' || dev_utf8[i] == '"') escaped[ei++] = '\\';
        escaped[ei++] = dev_utf8[i];
    }

    int w = mi.rcMonitor.right - mi.rcMonitor.left;
    int h = mi.rcMonitor.bottom - mi.rcMonitor.top;
    bool primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    int written = snprintf(
        ctx->buf + ctx->pos, (size_t)(ctx->max_len - ctx->pos),
        "%s{\"name\":\"%s\",\"x\":%ld,\"y\":%ld,\"width\":%d,\"height\":%d,\"scale\":1,\"primary\":%s}",
        ctx->count > 0 ? "," : "", escaped,
        (long)mi.rcMonitor.left, (long)mi.rcMonitor.top, w, h,
        primary ? "true" : "false"
    );
    if (written < 0 || ctx->pos + written >= ctx->max_len - 4) return FALSE;
    ctx->pos += written;
    ctx->count++;
    return TRUE;
}

int platform_window_get_monitors(char *out_json, int max_len)
{
    if (!out_json || max_len < 32) return 0;
    win_mon_ctx_t ctx = { out_json, snprintf(out_json, (size_t)max_len, "{\"monitors\":["), max_len, 0 };
    if (ctx.pos <= 0) return 0;
    EnumDisplayMonitors(NULL, NULL, enum_mon_cb, (LPARAM)&ctx);
    int end = snprintf(out_json + ctx.pos, (size_t)(max_len - ctx.pos), "]}");
    return (end > 0) ? ctx.pos + end : 0;
}

