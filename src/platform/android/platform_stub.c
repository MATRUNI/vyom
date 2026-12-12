#include "hash.h"
#include "json_util.h"
#include "registry.h"
#include "platform.h"



void platform_window_minimize(void) {}
void platform_window_toggle_maximize(void) {}
void platform_window_close(void) {}
void platform_window_start_drag(void) {}
void platform_window_set_size(int w, int h) { (void)w; (void)h; }
void platform_window_get_size(int *w, int *h) { *w = 800; *h = 600; }
void platform_window_set_position(int x, int y) { (void)x; (void)y; }
void platform_window_get_position(int *x, int *y) { *x = 0; *y = 0; }
void platform_window_center(void) {}
void platform_window_set_always_on_top(bool b) { (void)b; }
void platform_window_set_resizable(bool b) { (void)b; }
void platform_window_set_min_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_max_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_title(const char *t) { (void)t; }
bool platform_window_is_maximized(void) { return false; }
bool platform_window_is_minimized(void) { return false; }
char* platform_dialog_open_file(const char *t, const char *f) { (void)t; (void)f; return NULL; }
char* platform_dialog_save_file(const char *t, const char *f, const char *d) { (void)t; (void)f; (void)d; return NULL; }
char* platform_dialog_open_directory(const char *t) { (void)t; return NULL; }
void  platform_dialog_message(const char *t, const char *m, const char *ty) { (void)t; (void)m; (void)ty; }
bool  platform_dialog_confirm(const char *t, const char *m) { (void)t; (void)m; return true; }
void  platform_clipboard_write_text(const char *t) { (void)t; }
char* platform_clipboard_read_text(void) { return NULL; }
void  platform_clipboard_clear(void) {}
bool  platform_clipboard_has_text(void) { return false; }
char* platform_path_get_special(const char *n) { (void)n; return NULL; }
char* platform_fs_get_drives(void) { return "[]"; }
int platform_fs_watch(const char *path, bool recursive) {(void)path; (void)recursive; return 1;}
bool platform_fs_unwatch(int watch_id) {  (void)watch_id; return true;}
void platform_fs_watch_cleanup_all(void) {}
void  platform_notification_send(const char *t, const char *b, const char *i) { (void)t; (void)b; (void)i; }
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

