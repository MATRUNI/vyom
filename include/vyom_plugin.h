#ifndef VYOM_PLUGIN_H
#define VYOM_PLUGIN_H

#include "registry.h"
#include "worker.h"
#include <stdbool.h>
#include <stdint.h>

#define VYOM_PLUGIN_API_VERSION 1u

typedef struct {
    uint32_t       api_version;
    void         (*bind_command)(const char *name, app_command_fn handler);
    void         (*reply_send)(ipc_reply_t *reply, const char *json);
    void         (*reply_error)(ipc_reply_t *reply, const char *err);
    ipc_reply_t* (*reply_retain)(ipc_reply_t *reply);
    void         (*reply_release)(ipc_reply_t *reply);
    void         (*dispatch_main)(void (*fn)(void *), void *ctx);
    void         (*emit_event)(const char *event, const char *json);
    void         (*worker_submit)(vyom_worker_fn fn, void *arg);
    bool         (*scope_allow_fs)(const char *path, bool write);
} vyom_host_api_t;

// Every native Vyom plugin (.so / .dll / .dylib) must export this symbol:
//   bool vyom_plugin_init(const vyom_host_api_t *host);
// Optional cleanup symbol:
//   void vyom_plugin_shutdown(void);
typedef bool (*vyom_plugin_init_fn)(const vyom_host_api_t *host);
typedef void (*vyom_plugin_shutdown_fn)(void);

#ifdef APP_H
void plugin_init(const app_config_t *config);
#endif
bool plugin_load_path(const char *path);
void plugin_shutdown(void);

#endif
