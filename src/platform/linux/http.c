#include "http.h"
#include <libsoup/soup.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    SoupMessageHeaders *hdrs;
    bool has_content_type;
} linux_hdr_ctx_t;

static void append_req_header(const char *key, const char *val, void *ctx)
{
    linux_hdr_ctx_t *hctx = (linux_hdr_ctx_t *)ctx;
    if (g_ascii_strcasecmp(key, "Content-Type") == 0)
        hctx->has_content_type = true;
    soup_message_headers_append(hctx->hdrs, key, val);
}

static void collect_resp_header(const char *name, const char *value, gpointer user_data)
{
    GString *gs = (GString *)user_data;
    if (gs->len > 1) g_string_append_c(gs, ',');
    g_string_append_c(gs, '"');
    for (const char *p = name; *p; p++)
    {
        if (*p == '"' || *p == '\\') g_string_append_c(gs, '\\');
        g_string_append_c(gs, *p);
    }
    g_string_append(gs, "\":\"");
    for (const char *p = value; *p; p++)
    {
        if (*p == '"' || *p == '\\') g_string_append_c(gs, '\\');
        else if (*p == '\r' || *p == '\n') continue;
        g_string_append_c(gs, *p);
    }
    g_string_append_c(gs, '"');
}

static _Thread_local SoupSession *tl_http_session = NULL;

bool platform_http_request(const char *method, const char *url, const char *headers_json, const char *body, int timeout_ms, vyom_http_response_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    gint64 t0 = g_get_monotonic_time();
    if (!tl_http_session) tl_http_session = soup_session_new();
    guint timeout_sec = (guint)((timeout_ms + 999) / 1000);
    soup_session_set_timeout(tl_http_session, timeout_sec);

    SoupMessage *msg = soup_message_new(method && *method ? method : "GET", url);
    if (!msg)
    {
        out->error = g_strdup("Invalid URL or HTTP method");
        return false;
    }

    linux_hdr_ctx_t hctx = { soup_message_get_request_headers(msg), false };
    vyom_http_iter_headers(headers_json, append_req_header, &hctx);

    if (body && *body)
    {
        GBytes *req_bytes = g_bytes_new(body, strlen(body));
        soup_message_set_request_body_from_bytes(
            msg, hctx.has_content_type ? NULL : "application/json", req_bytes);
        g_bytes_unref(req_bytes);
    }

    GError *err = NULL;
    GBytes *resp_bytes = soup_session_send_and_read(tl_http_session, msg, NULL, &err);
    out->duration_ms = (uint64_t)((g_get_monotonic_time() - t0) / 1000);
    out->status = (int)soup_message_get_status(msg);

    GString *hdr_gs = g_string_new("{");
    soup_message_headers_foreach(soup_message_get_response_headers(msg), collect_resp_header, hdr_gs);
    g_string_append_c(hdr_gs, '}');
    out->headers_json = g_strdup(hdr_gs->str);
    g_string_free(hdr_gs, TRUE);

    if (resp_bytes)
    {
        gsize len = 0;
        const char *data = g_bytes_get_data(resp_bytes, &len);
        out->body = malloc(len + 1);
        if (out->body)
        {
            if (len > 0) memcpy(out->body, data, len);
            out->body[len] = '\0';
            out->body_len = len;
        }
        g_bytes_unref(resp_bytes);
    }

    if (err)
    {
        out->error = g_strdup(err->message);
        g_error_free(err);
    }

    g_object_unref(msg);
    return out->error == NULL;
}
