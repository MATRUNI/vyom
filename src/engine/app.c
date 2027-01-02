#include "app.h"
#include "platform.h"
#include "process.h"
#include "vault.h"
#include "scope.h"
#include "vyom_plugin.h"
#include "worker.h"

int app_run(const app_config_t *config, int argc, char *argv[]) {
    vault_init(config ? config->app_id : "com.vyom.app");
    scope_init(config);
    plugin_init(config);
    int res = platform_app_run(config, argc, argv);
    plugin_shutdown();
    worker_shutdown();
    platform_fs_watch_cleanup_all();
    process_cleanup_all();
    scope_shutdown();
    vault_shutdown();
    return res;
}
void app_emit(const char *event, const char *json_data) {
    platform_app_emit(event, json_data);
}