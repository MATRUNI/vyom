#include "http.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    HINTERNET hRequest;
} win_hdr_ctx_t;

static void win_add_header(const char *key, const char *val, void *ctx)
{
    win_hdr_ctx_t *wctx = (win_hdr_ctx_t *)ctx;
    char line[1200];
    snprintf(line, sizeof(line), "%s: %s", key, val);
    wchar_t wline[1200] = {0};
    MultiByteToWideChar(CP_UTF8, 0, line, -1, wline, 1199);
    WinHttpAddRequestHeaders(wctx->hRequest, wline, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
}

bool platform_http_request(
    const char *method,
    const char *url,
    const char *headers_json,
    const char *body,
    int         timeout_ms,
    vyom_http_response_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    ULONGLONG t0 = GetTickCount64();

    wchar_t wurl[2048] = {0};
    MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 2047);

    URL_COMPONENTS uc = {0};
    wchar_t host[256] = {0}, path[1792] = {0};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = 1791;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc))
    {
        out->error = _strdup("Invalid URL");
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"Vyom/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) { out->error = _strdup("WinHttpOpen failed"); return false; }

    WinHttpSetTimeouts(hSession, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); out->error = _strdup("WinHttpConnect failed"); return false; }

    wchar_t wmethod[16] = {0};
    MultiByteToWideChar(CP_UTF8, 0, method && *method ? method : "GET", -1, wmethod, 15);
    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, wmethod, path[0] ? path : L"/", NULL,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest)
    {
        WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        out->error = _strdup("WinHttpOpenRequest failed");
        return false;
    }

    win_hdr_ctx_t wctx = { hRequest };
    vyom_http_iter_headers(headers_json, win_add_header, &wctx);

    DWORD body_len = body ? (DWORD)strlen(body) : 0;
    BOOL sent = WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   (LPVOID)(body_len ? body : WINHTTP_NO_REQUEST_DATA),
                                   body_len, body_len, 0);
    if (!sent || !WinHttpReceiveResponse(hRequest, NULL))
    {
        out->duration_ms = (uint64_t)(GetTickCount64() - t0);
        out->error = _strdup("HTTP request failed");
        WinHttpCloseHandle(hRequest); WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD status = 0, status_sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    out->status = (int)status;
    out->headers_json = _strdup("{}");

    size_t cap = 4096, len = 0;
    char *acc = malloc(cap);
    DWORD avail = 0;
    while (acc && WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0)
    {
        if (len + avail + 1 > cap)
        {
            cap = (len + avail + 1) * 2;
            char *next = realloc(acc, cap);
            if (!next) break;
            acc = next;
        }
        DWORD read_now = 0;
        if (!WinHttpReadData(hRequest, acc + len, avail, &read_now) || read_now == 0) break;
        len += read_now;
    }
    if (acc) { acc[len] = '\0'; out->body = acc; out->body_len = len; }

    out->duration_ms = (uint64_t)(GetTickCount64() - t0);
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return true;
}
