#include "app.h"
#include <string.h>

void handle_system_info(const char *args, ipc_reply_t *reply) 
{
    (void)args;
    ipc_reply_send(reply, "{\"os\": \"Linux\", \"arch\": \"x86_64\"}");
}

void handle_test_emit(const char *args, ipc_reply_t *reply) 
{
    (void)args;
    app_emit("server_alert", "{\"msg\": \"Hello from C event!\", \"value\": 42}");
    ipc_reply_send(reply, "{\"status\": \"emitted\"}");
}

int main(int argc, char *argv[]) 
{
    app_bind_command("get_sysinfo", handle_system_info);
    window_config_t win_cfg = {
        .title = "Vyom",
        .width = 1200,
        .height = 800,
        .min_width = 600,
        .min_height = 400,
        .resizable = true,
        .decorations = false
    };

    webview_config_t web_cfg = {
        .url = "app://localhost/",
        .developer_extras = false,
        .disable_web_security = false,
        .javascript_enabled = true,
        .auto_load_images = true,
        .enable_local_storage = true,
        .enable_context_menu = true,
    };

    permissions_config_t perm_cfg = {0};

    app_config_t config = {
        .window = &win_cfg,
        .webview = &web_cfg,
        .app_id = "com.vyom.app",
        .dist_dir = "./dist",
        .app_name = "Vyom",
        .permissions = &perm_cfg
    };
    app_bind_command("trigger_alert", handle_test_emit);
    if (!vyom_config_load_embedded(&config))
        vyom_config_load(&config, "vyom.conf");

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--url") == 0 && i + 1 < argc) {
            web_cfg.url = argv[++i];
        } else if (strcmp(argv[i], "--devtools") == 0) {
            web_cfg.developer_extras = true;
        }
    }

    return app_run(&config, argc, argv);
}