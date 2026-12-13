#include "hash.h"
#include "json_util.h"
#include "registry.h"
#include "platform.h"

void  platform_tray_create(const char *t, const char *i) { (void)t; (void)i; }
void  platform_tray_set_tooltip(const char *t) { (void)t; }
void  platform_tray_set_menu(const tray_menu_item_t *it, int c) { (void)it; (void)c; }
void  platform_tray_destroy(void) {}
bool platform_process_write(int pid, const char *data, size_t len) { return pid > 0 && data && len > 0;}
void platform_process_close_stdin(int pid) { (void)pid; }
int platform_app_run(const app_config_t *config, int argc, char *argv[]){ (void)config; (void)argc; (void)argv; return 1;}
int platform_process_spawn(const char *cmd, const char *const *argv){ (void)cmd; (void)argv; return 1;}
bool platform_process_kill(int pid){ (void)pid; return false;}
bool platform_process_exec(const char *cmd, const char *const *argv, int timeout_ms, process_result_t *out){ (void)cmd; (void)argv; (void) timeout_ms; (void)out; return false;}

