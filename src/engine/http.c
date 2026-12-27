#include "http.h"
#include "json_util.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void vyom_http_response_free(vyom_http_response_t *res)
{
    if (!res) return;
    free(res->headers_json);
    free(res->body);
    free(res->error);
    memset(res, 0, sizeof(*res));
}

static const char* read_json_str(const char *p, char *out, size_t cap)
{
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    if (*p != '"') return NULL;
    p++;
    size_t i = 0;
    while (*p && *p != '"')
    {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p)
        {
            char esc = *p++;
            if (esc == 'n' || esc == 'r' || esc == 't') c = ' ';
            else c = (unsigned char)esc;
        }
        if (c == '\r' || c == '\n') continue; // prevent header injection
        if (i + 1 < cap) out[i++] = (char)c;
    }
    if (*p != '"') return NULL;
    out[i] = '\0';
    return p + 1;
}

void vyom_http_iter_headers(const char *headers_json, vyom_http_header_cb cb, void *ctx)
{
    if (!headers_json || !cb) return;
    const char *p = strchr(headers_json, '{');
    if (!p) return;
    p++;

    char key[128];
    char val[1024];
    while (*p)
    {
        while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',')) p++;
        if (!*p || *p == '}') break;

        p = read_json_str(p, key, sizeof(key));
        if (!p) break;
        while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (*p != ':') break;
        p++;
        p = read_json_str(p, val, sizeof(val));
        if (!p) break;

        if (key[0]) cb(key, val, ctx);
    }
}

static size_t json_escaped_len(const char *s, size_t len)
{
    size_t n = 0;
    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\' || c == '\n' || c == '\r' || c == '\t') n += 2;
        else if (c < 0x20) n += 6;
        else n += 1;
    }
    return n;
}

static size_t json_write_escaped(char *dst, const char *s, size_t len)
{
    size_t pos = 0;
    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { dst[pos++] = '\\'; dst[pos++] = (char)c; }
        else if (c == '\n') { dst[pos++] = '\\'; dst[pos++] = 'n'; }
        else if (c == '\r') { dst[pos++] = '\\'; dst[pos++] = 'r'; }
        else if (c == '\t') { dst[pos++] = '\\'; dst[pos++] = 't'; }
        else if (c < 0x20) { pos += (size_t)sprintf(dst + pos, "\\u%04x", c); }
        else dst[pos++] = (char)c;
    }
    return pos;
}

static const char* find_headers_slice(const char *args)
{
    if (!args) return NULL;
    const char *p = strstr(args, "\"headers\"");
    if (!p) return NULL;
    p += 9;
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    if (*p != ':') return NULL;
    p++;
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return (*p == '{') ? p : NULL;
}

void handle_http_request(const char *args, ipc_reply_t *reply)
{
    char url[2048] = {0};
    if (!json_get_string(args, "url", url, sizeof(url)) || !*url)
    {
        ipc_reply_error(reply, "Missing 'url' parameter");
        return;
    }
    if (strncmp(url, "http://", 7) != 0 && strncmp(url, "https://", 8) != 0)
    {
        ipc_reply_error(reply, "Only http:// and https:// URLs are supported");
        return;
    }

    char method[16] = "GET";
    json_get_string(args, "method", method, sizeof(method));
    for (int i = 0; method[i]; i++) method[i] = (char)toupper((unsigned char)method[i]);

    uint64_t tmo = json_get_uint64(args, "timeoutMs", 15000);
    if (tmo < 100) tmo = 100;
    if (tmo > 120000) tmo = 120000;

    char *body_buf = malloc(65536);
    const char *body_ptr = NULL;
    if (body_buf)
    {
        body_buf[0] = '\0';
        if (json_get_string(args, "body", body_buf, 65536))
            body_ptr = body_buf;
    }

    const char *headers_slice = find_headers_slice(args);
    vyom_http_response_t res = {0};
    platform_http_request(method, url, headers_slice ? headers_slice : "{}", body_ptr, (int)tmo, &res);
    free(body_buf);

    const char *hdrs = (res.headers_json && res.headers_json[0] == '{') ? res.headers_json : "{}";
    const char *bptr = res.body ? res.body : "";
    size_t blen = res.body ? res.body_len : 0;
    const char *eptr = res.error ? res.error : "";
    size_t elen = strlen(eptr);

    size_t total = 160 + strlen(hdrs) + json_escaped_len(bptr, blen) + json_escaped_len(eptr, elen);
    char *json = malloc(total);
    if (!json)
    {
        vyom_http_response_free(&res);
        ipc_reply_error(reply, "Out of memory");
        return;
    }

    size_t pos = (size_t)sprintf(
        json, "{\"status\":%d,\"durationMs\":%llu,\"headers\":%s,\"body\":\"",
        res.status, (unsigned long long)res.duration_ms, hdrs
    );
    pos += json_write_escaped(json + pos, bptr, blen);
    if (elen > 0)
    {
        pos += (size_t)sprintf(json + pos, "\",\"error\":\"");
        pos += json_write_escaped(json + pos, eptr, elen);
        pos += (size_t)sprintf(json + pos, "\"}");
    }
    else
    {
        pos += (size_t)sprintf(json + pos, "\",\"error\":null}");
    }
    json[pos] = '\0';

    ipc_reply_send(reply, json);
    free(json);
    vyom_http_response_free(&res);
}
