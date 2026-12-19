#include "app.h"
#include "platform.h"
#include "process.h"
#include "vault.h"

int app_run(const app_config_t *config, int argc, char *argv[]) {
    vault_init(config ? config->app_id : "com.vyom.app");
    int res = platform_app_run(config, argc, argv);
    platform_fs_watch_cleanup_all();
    process_cleanup_all();
    vault_shutdown();
    return res;
}
void app_emit(const char *event, const char *json_data) {
    platform_app_emit(event, json_data);
}