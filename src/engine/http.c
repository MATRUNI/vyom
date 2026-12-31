#include "http.h"
#include "json_util.h"
#include "worker.h"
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

typedef struct {
    ipc_reply_t *reply;
    char         url[2048];
    char         method[16];
    int          timeout_ms;
    char        *args_copy;
    char        *body_buf;
    char        *json_out;
} http_async_job_t;

static void http_finish_on_main(void *ctx)
{
    http_async_job_t *job = (http_async_job_t *)ctx;
    if (!job) return;
    if (job->json_out)
        ipc_reply_send(job->reply, job->json_out);
    else
        ipc_reply_error(job->reply, "Out of memory");
    ipc_reply_release(job->reply);
    free(job->json_out);
    free(job->args_copy);
    free(job->body_buf);
    free(job);
}

static void http_run_worker(void *ctx)
{
    http_async_job_t *job = (http_async_job_t *)ctx;
    const char *headers_slice = find_headers_slice(job->args_copy);
    vyom_http_response_t res = {0};
    platform_http_request(
        job->method, job->url,
        headers_slice ? headers_slice : "{}",
        job->body_buf, job->timeout_ms, &res
    );

    const char *hdrs = (res.headers_json && res.headers_json[0] == '{') ? res.headers_json : "{}";
    const char *bptr = res.body ? res.body : "";
    size_t blen = res.body ? res.body_len : 0;
    const char *eptr = res.error ? res.error : "";
    size_t elen = strlen(eptr);

    size_t total = 160 + strlen(hdrs) + json_escaped_len(bptr, blen) + json_escaped_len(eptr, elen);
    char *json = malloc(total);
    if (json)
    {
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
        job->json_out = json;
    }
    vyom_http_response_free(&res);
    platform_dispatch_main(http_finish_on_main, job);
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

    http_async_job_t *job = calloc(1, sizeof(http_async_job_t));
    if (!job) { ipc_reply_error(reply, "Out of memory"); return; }

    job->reply = ipc_reply_retain(reply);
    if (!job->reply) { free(job); ipc_reply_error(reply, "IPC retain failed"); return; }

    snprintf(job->url, sizeof(job->url), "%s", url);
    snprintf(job->method, sizeof(job->method), "GET");
    json_get_string(args, "method", job->method, sizeof(job->method));
    for (int i = 0; job->method[i]; i++) job->method[i] = (char)toupper((unsigned char)job->method[i]);

    uint64_t tmo = json_get_uint64(args, "timeoutMs", 15000);
    if (tmo < 100) tmo = 100;
    if (tmo > 120000) tmo = 120000;
    job->timeout_ms = (int)tmo;

    if (args && strstr(args, "\"headers\""))
    {
        size_t alen = strlen(args);
        job->args_copy = malloc(alen + 1);
        if (job->args_copy) memcpy(job->args_copy, args, alen + 1);
    }
    if (args && strstr(args, "\"body\""))
    {
        job->body_buf = malloc(65536);
        if (job->body_buf)
        {
            job->body_buf[0] = '\0';
            if (!json_get_string(args, "body", job->body_buf, 65536))
            {
                free(job->body_buf);
                job->body_buf = NULL;
            }
        }
    }

    worker_submit(http_run_worker, job);
}
