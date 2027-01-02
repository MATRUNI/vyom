#ifndef APP_H
#define APP_H

#include "ipc.h"

#include <stdbool.h>

typedef struct {
    const char *title;
    int width;
    int height;

    int min_width;
    int min_height;

    int max_width;
    int max_height;

    bool resizable;
    bool decorations;
    bool maximized;
    bool fullscreen;
    bool center_window;

    const char *icon_name;
} window_config_t;


typedef struct {
    const char *url;
    const char *user_agent;
    const char *custom_css;
    const char *startup_script;

    bool javascript_enabled;
    bool developer_extras;
    bool disable_web_security;

    bool auto_load_images;
    bool javascript_can_open_windows;
    bool enable_local_storage;
    bool enable_context_menu;
} webview_config_t;

typedef enum {
    SCOPE_DENY = 0,
    SCOPE_READONLY = 1,
    SCOPE_READWRITE = 2
} scope_perm_t;

typedef struct {
    scope_perm_t fs_documents;
    scope_perm_t fs_downloads;
    scope_perm_t fs_desktop;
    scope_perm_t fs_pictures;
    scope_perm_t fs_videos;
    scope_perm_t fs_music;
    scope_perm_t fs_temp;
    scope_perm_t fs_home;
    const char  *fs_allow;

    bool         process;
    const char  *process_allow;
} permissions_config_t;

typedef struct {
    window_config_t *window;
    webview_config_t *webview;
    permissions_config_t *permissions;
    const char *dist_dir;
    const char *app_name;
    const char *app_id;
    bool        single_instance;
    const char *protocol;
    const char *plugins;

} app_config_t;

int app_run(const app_config_t *config, int argc, char *argv[]);

void app_emit(const char *event, const char *json_data);

void vyom_config_load(app_config_t *config, const char *path);

bool vyom_config_load_embedded(app_config_t *config);

bool is_valid_app_id(const char *val);

#endif