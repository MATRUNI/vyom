#ifndef VYOM_HTTP_H
#define VYOM_HTTP_H

#include "platform.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int         status;
    uint64_t    duration_ms;
    char       *headers_json; // Heap-allocated JSON object string (e.g. {"content-type":"..."})
    char       *body;         // Heap-allocated UTF-8 response body
    size_t      body_len;
    char       *error;        // Heap-allocated error message if status == 0 / failed
} vyom_http_response_t;

typedef void (*vyom_http_header_cb)(const char *key, const char *val, void *ctx);

// Engine IPC handler: vyom:http:request
void handle_http_request(const char *args, ipc_reply_t *reply);

// Zero-allocation iterator over a JSON object string {"k":"v",...}
void vyom_http_iter_headers(const char *headers_json, vyom_http_header_cb cb, void *ctx);

// Implemented per platform (linux, windows, macos, android)
bool platform_http_request(
    const char *method,
    const char *url,
    const char *headers_json,
    const char *body,
    int         timeout_ms,
    vyom_http_response_t *out
);

void vyom_http_response_free(vyom_http_response_t *res);

#endif
