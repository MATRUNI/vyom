#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "internal.h"
#include "bridge.h"
#include "memi.h"
#include "ipc.h"
#include "process.h"

GtkWidget *g_active_webview = NULL;
GtkWidget *g_active_window = NULL;

static char g_pending_deep_link[1024] = {0};

static void emit_url_event(const char *event, const char *url)
{
    if (!url || !*url) return;
    char *esc = g_strescape(url, NULL);
    char *json = g_strdup_printf("{\"url\":\"%s\"}", esc ? esc : "");
    app_emit(event, json);
    g_free(esc);
    g_free(json);
}

static void on_uri_scheme_request(WebKitURISchemeRequest *request, gpointer user_data)
{
    const char *root_dir = (const char *)user_data; // "./dist"
    const char *path = webkit_uri_scheme_request_get_path(request); // e.g. "/assets/main.js"
    if (!path || strcmp(path, "/") == 0 || *path == '\0')
        path = "/index.html";
    if (strstr(path, "..") != NULL)
    {
        GError *err = g_error_new(G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "Forbidden");
        webkit_uri_scheme_request_finish_error(request, err);
        g_error_free(err);
        return;
    }
    char full_path[1024];
    snprintf(full_path, sizeof(full_path), "%s%s", root_dir, path);

    GFile *file = g_file_new_for_path(full_path);
    GFileInputStream *stream = g_file_read(file, NULL, NULL);

    if (!stream)
    {
        g_object_unref(file);
        snprintf(full_path, sizeof(full_path), "%s/index.html", root_dir);
        file = g_file_new_for_path(full_path);
        stream = g_file_read(file, NULL, NULL);
        if (!stream)
        {
            GError *err = g_error_new(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Not Found");
            webkit_uri_scheme_request_finish_error(request, err);
            g_error_free(err);
            g_object_unref(file);
            return;
        }
    }

    struct stat st;
    stat(full_path, &st);
    gint64 total_size = (gint64)st.st_size;
    const char *mime = get_memi_type(full_path);

    // Check for HTTP Range header (crucial for 4K/8K video streaming & seeking)
    SoupMessageHeaders *req_headers = webkit_uri_scheme_request_get_http_headers(request);
    const char *range_header = req_headers ? soup_message_headers_get_one(req_headers, "Range") : NULL;
    if (range_header && g_str_has_prefix(range_header, "bytes="))
    {
        gint64 start = 0, end = total_size - 1;
        const char *range_val = range_header + 6; // skip "bytes="
        char **parts = g_strsplit(range_val, "-", 2);
        if (parts[0] && parts[0][0] != '\0')
            start = g_ascii_strtoll(parts[0], NULL, 10);
        if (parts[1] && parts[1][0] != '\0')
            end = g_ascii_strtoll(parts[1], NULL, 10);
        g_strfreev(parts);

        if (start >= total_size)
        {
            GError *err = g_error_new(G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Requested range not satisfiable");
            webkit_uri_scheme_request_finish_error(request, err);
            g_error_free(err);
            g_object_unref(stream);
            g_object_unref(file);
            return;
        }
        if (end >= total_size)
            end = total_size - 1;

        gint64 content_length = (end - start) + 1;
        if (G_IS_SEEKABLE(stream))
            g_seekable_seek(G_SEEKABLE(stream), start, G_SEEK_SET, NULL, NULL);

        WebKitURISchemeResponse *response = webkit_uri_scheme_response_new(G_INPUT_STREAM(stream), content_length);
        webkit_uri_scheme_response_set_status(response, 206, "Partial Content");
        webkit_uri_scheme_response_set_content_type(response, mime);
        SoupMessageHeaders *resp_headers = soup_message_headers_new(SOUP_MESSAGE_HEADERS_RESPONSE);
        char content_range[128];
        snprintf(content_range, sizeof(content_range), "bytes %" G_GINT64_FORMAT "-%" G_GINT64_FORMAT "/%" G_GINT64_FORMAT,
                 start, end, total_size);
        soup_message_headers_append(resp_headers, "Accept-Ranges", "bytes");
        soup_message_headers_append(resp_headers, "Content-Range", content_range);
        // WebKit adopts resp_headers (do NOT call soup_message_headers_unref!)
        webkit_uri_scheme_response_set_http_headers(response, resp_headers);
        webkit_uri_scheme_request_finish_with_response(request, response);
        g_object_unref(response);
    }
    else
    {
        webkit_uri_scheme_request_finish(request, G_INPUT_STREAM(stream), total_size, mime);
    }

    g_object_unref(stream);
    g_object_unref(file);
}

static void on_load_changed(WebKitWebView *webview, WebKitLoadEvent load_event, gpointer user_data)
{
    (void)webview; (void)user_data;
    if (load_event == WEBKIT_LOAD_STARTED)
        process_cleanup_all();
    if (load_event == WEBKIT_LOAD_FINISHED && g_pending_deep_link[0]) 
    {
        emit_url_event("app:deep-link", g_pending_deep_link);
        g_pending_deep_link[0] = '\0';
    }
}

static gboolean disable_context_menu(WebKitWebView *webview, WebKitContextMenu *context_menu, GdkEvent *event, gpointer user_data)
{
    (void)webview;
    (void)context_menu;
    (void)event;
    (void)user_data;
    return TRUE;
}

static bool is_external_url(const char *uri)
{
    if (!uri) return false;
    if (strncmp(uri, "app://", 6) == 0) return false;
    if (strncmp(uri, "http://localhost", 16) == 0 || strncmp(uri, "http://127.0.0.1", 16) == 0) return false;
    return strncmp(uri, "https://", 8) == 0 || strncmp(uri, "http://", 7) == 0 || strncmp(uri, "mailto:", 7) == 0;
}

bool platform_shell_open_external(const char *url)
{
    if (!url || !*url) return false;
    GError *err = NULL;
    gboolean ok = g_app_info_launch_default_for_uri(url, NULL, &err);
    if (err) g_error_free(err);
    return ok == TRUE;
}

static gboolean on_decide_policy(WebKitWebView *webview, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type, gpointer user_data)
{
    (void)webview; (void)user_data;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION ||
        type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION)
    {
        WebKitNavigationAction *action = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        WebKitURIRequest *req = webkit_navigation_action_get_request(action);
        const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
        if (is_external_url(uri))
        {
            platform_shell_open_external(uri);
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
    }
    return FALSE;
}

static GtkWidget* on_create_webview(WebKitWebView *webview, WebKitNavigationAction *action, gpointer user_data)
{
    (void)webview; (void)user_data;
    WebKitURIRequest *req = webkit_navigation_action_get_request(action);
    const char *uri = req ? webkit_uri_request_get_uri(req) : NULL;
    if (is_external_url(uri))
        platform_shell_open_external(uri);
    return NULL; // never spawn a second WebView window
}

static void activate_callback(GtkApplication *app, gpointer user_data)
{
    app_config_t *con = (app_config_t *)user_data;

    GtkWidget *window = gtk_application_window_new(app);
    g_active_window = window;
    gtk_window_set_title(GTK_WINDOW(window), con->window->title);
    gtk_window_set_default_size(GTK_WINDOW(window), con->window->width, con->window->height);

    WebKitWebContext *context = webkit_web_context_get_default();
    WebKitSecurityManager *sm = webkit_web_context_get_security_manager(context);
    webkit_security_manager_register_uri_scheme_as_cors_enabled(sm, "app");
    webkit_security_manager_register_uri_scheme_as_secure(sm, "app");
    webkit_web_context_register_uri_scheme(context, "app", on_uri_scheme_request,(gpointer)(con->dist_dir ? con->dist_dir : "./dist"), NULL);

    const char *app_id = (con->app_id && *con->app_id) ? con->app_id : "com.vyom.app";
    char *data_dir  = g_build_filename(g_get_user_data_dir(), app_id, "webview", NULL);
    char *cache_dir = g_build_filename(g_get_user_cache_dir(), app_id, "webview", NULL);
    WebKitNetworkSession *session = webkit_network_session_new(data_dir, cache_dir);
    g_mkdir_with_parents(data_dir, 0700);
    char *cookie_file = g_build_filename(data_dir, "cookies.sqlite", NULL);
    WebKitCookieManager *cookies = webkit_network_session_get_cookie_manager(session);
    webkit_cookie_manager_set_persistent_storage(cookies, cookie_file, WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    g_free(cookie_file);
    g_free(data_dir);
    g_free(cache_dir);

    GtkWidget *webview = GTK_WIDGET(g_object_new(
        WEBKIT_TYPE_WEB_VIEW,
        "network-session", session,
        NULL
    ));
    g_object_unref(session);
    g_active_webview = webview;
    g_signal_connect(webview, "decide-policy", G_CALLBACK(on_decide_policy), NULL);
    g_signal_connect(webview, "create", G_CALLBACK(on_create_webview), NULL);
    g_signal_connect(webview, "load-changed", G_CALLBACK(on_load_changed), NULL);
    gtk_widget_set_hexpand(webview, TRUE);
    gtk_widget_set_vexpand(webview, TRUE);

    WebKitSettings *settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(webview));
    webkit_settings_set_disable_web_security(settings, con->webview->disable_web_security);
    webkit_settings_set_enable_media(settings, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(settings, FALSE);
    webkit_settings_set_media_playback_allows_inline(settings, TRUE);
    webkit_settings_set_hardware_acceleration_policy(settings, WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS);
    webkit_settings_set_enable_webgl(settings, TRUE);
    webkit_settings_set_enable_smooth_scrolling(settings, TRUE);
    if (con->webview->developer_extras)
    {
        webkit_settings_set_enable_developer_extras(settings, con->webview->developer_extras);
        WebKitWebInspector *inspector = webkit_web_view_get_inspector(WEBKIT_WEB_VIEW(webview));
        webkit_web_inspector_show(inspector);
    }

    gtk_window_set_resizable(GTK_WINDOW(window), con->window->resizable);
    gtk_widget_set_size_request(window, con->window->min_width, con->window->min_height);
    gtk_window_set_decorated(GTK_WINDOW(window), con->window->decorations);
    gtk_window_set_child(GTK_WINDOW(window), webview);

    if (con->window->maximized) gtk_window_maximize(GTK_WINDOW(window));
    if (con->window->fullscreen) gtk_window_fullscreen(GTK_WINDOW(window));

    GtkIconTheme *icon_theme = gtk_icon_theme_get_for_display(gdk_display_get_default());
    char exe_buf[1024] = {0};
    ssize_t exe_len = readlink("/proc/self/exe", exe_buf, sizeof(exe_buf) - 1);
    if (icon_theme && exe_len > 0)
    {
        exe_buf[exe_len] = '\0';
        char *exe_dir = g_path_get_dirname(exe_buf);
        char *icons_dir = g_build_filename(exe_dir, "icons", NULL);
        gtk_icon_theme_add_search_path(icon_theme, icons_dir);
        gtk_icon_theme_add_search_path(icon_theme, exe_dir);
        g_free(icons_dir);
        g_free(exe_dir);
    }
    const char *win_icon = (con->window->icon_name && *con->window->icon_name)
        ? con->window->icon_name
        : ((icon_theme && gtk_icon_theme_has_icon(icon_theme, app_id)) ? app_id : "icon");
    gtk_window_set_default_icon_name(win_icon);
    gtk_window_set_icon_name(GTK_WINDOW(window), win_icon);

    if (con->webview->user_agent)
        webkit_settings_set_user_agent(settings, con->webview->user_agent);

    webkit_settings_set_enable_javascript(settings, con->webview->javascript_enabled);
    webkit_settings_set_auto_load_images(settings, con->webview->auto_load_images);
    webkit_settings_set_javascript_can_open_windows_automatically(settings, con->webview->javascript_can_open_windows);

    if (!con->webview->enable_context_menu)
        g_signal_connect(webview, "context-menu",G_CALLBACK(disable_context_menu), NULL);

    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(webview));
    ipc_init(manager);

    WebKitUserScript *bridge_script = webkit_user_script_new(
        bridge_js,
        WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        NULL, NULL
    );
    webkit_user_content_manager_add_script(manager, bridge_script);
    webkit_user_script_unref(bridge_script);

    if (con->webview->startup_script)
    {
        WebKitUserScript *script = webkit_user_script_new(
            con->webview->startup_script,
            WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
            WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
            NULL, NULL
        );
        webkit_user_content_manager_add_script(manager, script);
        webkit_user_script_unref(script);
    }

    if (con->webview->custom_css)
    {
        WebKitUserStyleSheet *style = webkit_user_style_sheet_new(
            con->webview->custom_css,
            WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
            WEBKIT_USER_STYLE_LEVEL_USER,
            NULL, NULL
        );
        webkit_user_content_manager_add_style_sheet(manager, style);
        webkit_user_style_sheet_unref(style);
    }

    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(webview), con->webview->url);
    gtk_window_present(GTK_WINDOW(window));
}

static gint on_command_line(GApplication *app, GApplicationCommandLine *cmdline, gpointer user_data)
{
    const app_config_t *con = (const app_config_t *)user_data;
    gint n_args = 0;
    gchar **args = g_application_command_line_get_arguments(cmdline, &n_args);

    const char *deep_link = NULL;
    if (con && con->protocol && n_args > 1) 
    {
        size_t plen = strlen(con->protocol);
        for (int i = 1; i < n_args; i++) 
        {
            if (strncmp(args[i], con->protocol, plen) == 0 && strncmp(args[i] + plen, "://", 3) == 0) 
            {
                deep_link = args[i];
                break;
            }
        }
    }

    if (g_active_window) 
    {
        gtk_window_present(GTK_WINDOW(g_active_window));
        const char *arg1 = (n_args > 1) ? args[1] : "";
        char *esc = g_strescape(arg1, NULL);
        char *json = g_strdup_printf("{\"args\":[\"%s\"]}", esc ? esc : "");
        app_emit("app:second-instance", json);
        g_free(esc);
        g_free(json);
        if (deep_link) emit_url_event("app:deep-link", deep_link);
    } else 
    {
        if (deep_link) snprintf(g_pending_deep_link, sizeof(g_pending_deep_link), "%s", deep_link);
        g_application_activate(app);
    }

    g_strfreev(args);
    return 0;
}

static void register_linux_protocol(const app_config_t *config)
{
    if (!config || !config->protocol || !*config->protocol) return;

    char exe[1024] = {0};
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return;
    exe[n] = '\0';

    const char *app_id = (config->app_id && *config->app_id) ? config->app_id : "com.vyom.app";
    const char *name   = (config->app_name && *config->app_name) ? config->app_name : "Vyom";

    char *apps_dir = g_build_filename(g_get_user_data_dir(), "applications", NULL);
    g_mkdir_with_parents(apps_dir, 0755);

    char desktop_name[300];
    snprintf(desktop_name, sizeof(desktop_name), "%s.desktop", app_id);
    char *desktop_path = g_build_filename(apps_dir, desktop_name, NULL);

    char cwd[1024] = {0};
    if (!getcwd(cwd, sizeof(cwd))) cwd[0] = '\0';

    if (access(desktop_path, F_OK) != 0)
    {
        FILE *fp = fopen(desktop_path, "w");
        if (fp) 
        {
            fprintf(fp,
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=%s\n"
                "Exec=\"%s\" %%u\n"
                "%s%s%s"
                "StartupWMClass=%s\n"
                "MimeType=x-scheme-handler/%s;\n"
                "NoDisplay=true\n",
                name, exe,
                cwd[0] ? "Path=" : "", cwd[0] ? cwd : "", cwd[0] ? "\n" : "",
                app_id, config->protocol);
            fclose(fp);
        }
    }
    char *cmd = g_strdup_printf(
        "sh -c 'xdg-mime default \"%s\" \"x-scheme-handler/%s\"; update-desktop-database \"%s\" >/dev/null 2>&1 || true'",
        desktop_name, config->protocol, apps_dir);
    g_spawn_command_line_async(cmd, NULL);
    g_free(cmd);
    g_free(desktop_path);
    g_free(apps_dir);
}

int platform_app_run(const app_config_t *config, int argc, char *argv[])
{
    if (config && config->protocol && *config->protocol)
        register_linux_protocol(config);
    bool unique = (config && (config->single_instance || config->protocol));
    if (config && config->app_name)
        g_set_application_name(config->app_name);

    GtkApplication *app = gtk_application_new(
        (config && config->app_id) ? config->app_id : "com.vyom.app",
        unique ? G_APPLICATION_HANDLES_COMMAND_LINE : G_APPLICATION_NON_UNIQUE
    );
    g_signal_connect(app, "activate", G_CALLBACK(activate_callback), (gpointer)config);
    if (unique)
        g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), (gpointer)config);

    g_application_run(G_APPLICATION(app), unique ? argc : 0, unique ? argv : NULL);
    g_object_unref(app);
    return 0;
}

void platform_app_emit(const char *event, const char *json_data)
{
    if (!g_active_webview || !event) return;

    const char *payload = (json_data && *json_data) ? json_data : "null";

    char *script = g_strdup_printf("window.vyom._emit(\"%s\", %s);", event, payload);
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(g_active_webview), script, -1, NULL, NULL, NULL, NULL, NULL);
    g_free(script);
}
