#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#ifdef _WIN32
  #include <windows.h>
#elif defined(__APPLE__)
  #include <mach-o/dyld.h>
#endif
#include "app.h"
#include "hash.h"

#define HASH_CFG_APP_NAME                       0xaba0c2f3u // wyhash32("app.name")
#define HASH_CFG_APP_ID                         0x8ecb69e4u // wyhash32("app.id")
#define HASH_CFG_APP_DIST_DIR                   0x85dce163u // wyhash32("app.dist_dir")
#define HASH_CFG_WINDOW_TITLE                   0xf6c05376u // wyhash32("window.title")
#define HASH_CFG_WINDOW_WIDTH                   0x8db10525u // wyhash32("window.width")
#define HASH_CFG_WINDOW_HEIGHT                  0x8ba5e9beu // wyhash32("window.height")
#define HASH_CFG_WINDOW_MIN_WIDTH               0x343e43abu // wyhash32("window.min_width")
#define HASH_CFG_WINDOW_MIN_HEIGHT              0x14ae03deu // wyhash32("window.min_height")
#define HASH_CFG_WINDOW_RESIZABLE               0x92fd1bf5u // wyhash32("window.resizable")
#define HASH_CFG_WINDOW_DECORATIONS             0xef0a55f9u // wyhash32("window.decorations")
#define HASH_CFG_WINDOW_MAXIMIZED               0xa0ddabc8u // wyhash32("window.maximized")
#define HASH_CFG_WINDOW_FULLSCREEN              0xe1523af6u // wyhash32("window.fullscreen")
#define HASH_CFG_WEBVIEW_URL                    0x698d4c28u // wyhash32("webview.url")
#define HASH_CFG_WEBVIEW_DEVTOOLS               0x2a44206du // wyhash32("webview.devtools")
#define HASH_CFG_WEBVIEW_DISABLE_WEB_SECURITY   0xab60354bu // wyhash32("webview.disable_web_security")
#define HASH_CFG_WINDOW_MAX_WIDTH               0x1f0a0866u // wyhash32("window.max_width")
#define HASH_CFG_WINDOW_MAX_HEIGHT              0xfe95596au // wyhash32("window.max_height")
#define HASH_CFG_WINDOW_CENTER_WINDOW           0x50832448u // wyhash32("window.center_window")
#define HASH_CFG_WINDOW_ICON_NAME               0xdfc78918u // wyhash32("window.icon_name")
#define HASH_CFG_WEBVIEW_USER_AGENT             0x320512fdu // wyhash32("webview.user_agent")
#define HASH_CFG_WEBVIEW_CUSTOM_CSS             0x308c9bd3u // wyhash32("webview.custom_css")
#define HASH_CFG_WEBVIEW_STARTUP_SCRIPT         0x099fafc4u // wyhash32("webview.startup_script")
#define HASH_CFG_WEBVIEW_JAVASCRIPT_ENABLED     0x4448be13u // wyhash32("webview.javascript_enabled")
#define HASH_CFG_WEBVIEW_AUTO_LOAD_IMAGES       0x1bf4d1acu // wyhash32("webview.auto_load_images")
#define HASH_CFG_WEBVIEW_JS_CAN_OPEN_WINDOWS    0x99f7d8d0u // wyhash32("webview.javascript_can_open_windows")
#define HASH_CFG_WEBVIEW_ENABLE_LOCAL_STORAGE   0x5978bd76u // wyhash32("webview.enable_local_storage")
#define HASH_CFG_WEBVIEW_ENABLE_CONTEXT_MENU    0x9e52ffccu // wyhash32("webview.enable_context_menu")

#define HASH_CFG_PERM_FS_DOCUMENTS              0xeff99781u // wyhash32("permissions.fs.documents")
#define HASH_CFG_PERM_FS_DOWNLOADS              0xce4c90bcu // wyhash32("permissions.fs.downloads")
#define HASH_CFG_PERM_FS_DESKTOP                0x9299b802u // wyhash32("permissions.fs.desktop")
#define HASH_CFG_PERM_FS_PICTURES               0xf3ce6156u // wyhash32("permissions.fs.pictures")
#define HASH_CFG_PERM_FS_VIDEOS                 0x309b4d6bu // wyhash32("permissions.fs.videos")
#define HASH_CFG_PERM_FS_MUSIC                  0x014084e7u // wyhash32("permissions.fs.music")
#define HASH_CFG_PERM_FS_TEMP                   0x5edb3e2eu // wyhash32("permissions.fs.temp")
#define HASH_CFG_PERM_FS_HOME                   0x1ee2b642u // wyhash32("permissions.fs.home")
#define HASH_CFG_PERM_FS_ALLOW                  0xab874717u // wyhash32("permissions.fs.allow")
#define HASH_CFG_PERM_PROCESS                   0x8ea3962bu // wyhash32("permissions.process")
#define HASH_CFG_PERM_PROCESS_ALLOW             0x72423fd3u // wyhash32("permissions.process.allow")
#define HASH_CFG_APP_SINGLE_INSTANCE 0x86d1c6b3u // wyhash32("app.single_instance")
#define HASH_CFG_APP_PROTOCOL        0xd78edda8u // wyhash32("app.protocol")
#define HASH_CFG_APP_PLUGINS         0xa4c03e4du // wyhash32("app.plugins")

static int copy_str(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || src == NULL || cap == 0)
        return -1;

    int ret = snprintf(dst, cap, "%s", src);

    if (ret < 0)
        return -1;

    return (size_t)ret >= cap ? 1 : 0;
}

static char *trim(char *s)
{
    if (s == NULL || *s == '\0') return s;
    char *start = s;
    size_t len = strlen(start);
    if (len == 0) return start;
    char *end = start + len - 1;
    if (*start == ' ') start++;
    if (end >= start && (*end == ' ' || *end == '\r')) *end-- = '\0';

    if (*start == ' ' || *start == '\t')
    {
        while (*start == ' ' || *start == '\t') start++;
    }
    if (end >= start && (*end == ' ' || *end == '\t' || *end == '\r'))
    {
        while (end >= start && (*end == ' ' || *end == '\t' || *end == '\r'))
        {
            *end-- = '\0';
        }
    }
    return start;
}

bool is_valid_app_id(const char *val)
{
    if (val == NULL || *val == '\0' || val[0]=='.')
        return false;

    for (const unsigned char *p = (const unsigned char *)val; *p; p++) {
        if (!isalnum(*p) && *p != '.' && *p != '_' && *p != '-')
            return false;

        if (*p == '.' && p[1] == '.')
            return false;
    }

    return true;
}

static scope_perm_t parse_scope_perm(const char *val)
{
    if (!val) return SCOPE_DENY;
    if (strcmp(val, "true") == 0 || strcmp(val, "rw") == 0 || strcmp(val, "readwrite") == 0)
        return SCOPE_READWRITE;
    if (strcmp(val, "ro") == 0 || strcmp(val, "readonly") == 0)
        return SCOPE_READONLY;
    return SCOPE_DENY;
}

void make_changes(char *key, char *val, app_config_t *config)
{
    if (!key || !val || !config)
        return;

    switch (wyhash32(key))
    {
        case HASH_CFG_APP_NAME: 
        {
            static char app_name[256];
            copy_str(app_name, sizeof(app_name), val);
            config->app_name = app_name;
            break;
        }

        case HASH_CFG_APP_ID: 
        {
            static char app_id[256];
            if (is_valid_app_id(val)) {
                copy_str(app_id, sizeof(app_id), val);
                config->app_id = app_id;
            }
            break;
        }

        case HASH_CFG_APP_DIST_DIR: 
        {
            static char dist_dir[256];
            copy_str(dist_dir, sizeof(dist_dir), val);
            config->dist_dir = dist_dir;
            break;
        }

        case HASH_CFG_WINDOW_TITLE: 
        {
            if (!config->window) break;
            static char title[256];
            copy_str(title, sizeof(title), val);
            config->window->title = title;
            break;
        }

        case HASH_CFG_WINDOW_WIDTH:
            if (config->window)
                config->window->width = atoi(val);
            break;

        case HASH_CFG_WINDOW_HEIGHT:
            if (config->window)
                config->window->height = atoi(val);
            break;

        case HASH_CFG_WINDOW_MIN_WIDTH:
            if (config->window)
                config->window->min_width = atoi(val);
            break;

        case HASH_CFG_WINDOW_MIN_HEIGHT:
            if (config->window)
                config->window->min_height = atoi(val);
            break;

        case HASH_CFG_WINDOW_RESIZABLE:
            if (config->window)
                config->window->resizable = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WINDOW_DECORATIONS:
            if (config->window)
                config->window->decorations = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WINDOW_MAXIMIZED:
            if (config->window)
                config->window->maximized = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WINDOW_FULLSCREEN:
            if (config->window)
                config->window->fullscreen = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_URL: 
        {
            if (!config->webview) break;
            static char url[256];
            copy_str(url, sizeof(url), val);
            config->webview->url = url;
            break;
        }

        case HASH_CFG_WEBVIEW_DEVTOOLS:
            if (config->webview)
                config->webview->developer_extras = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_DISABLE_WEB_SECURITY:
            if (config->webview)
                config->webview->disable_web_security = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WINDOW_MAX_WIDTH:
            if (config->window)
                config->window->max_width = atoi(val);
            break;

        case HASH_CFG_WINDOW_MAX_HEIGHT:
            if (config->window)
                config->window->max_height = atoi(val);
            break;

        case HASH_CFG_WINDOW_CENTER_WINDOW:
            if (config->window)
                config->window->center_window = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WINDOW_ICON_NAME: 
        {
            if (!config->window) break;
            static char icon_name[256];
            copy_str(icon_name, sizeof(icon_name), val);
            config->window->icon_name = icon_name;
            break;
        }

        case HASH_CFG_WEBVIEW_USER_AGENT: 
        {
            if (!config->webview) break;
            static char user_agent[256];
            copy_str(user_agent, sizeof(user_agent), val);
            config->webview->user_agent = user_agent;
            break;
        }

        case HASH_CFG_WEBVIEW_CUSTOM_CSS: 
        {
            if (!config->webview) break;
            static char custom_css[256];
            copy_str(custom_css, sizeof(custom_css), val);
            config->webview->custom_css = custom_css;
            break;
        }

        case HASH_CFG_WEBVIEW_STARTUP_SCRIPT: 
        {
            if (!config->webview) break;
            static char startup_script[256];
            copy_str(startup_script, sizeof(startup_script), val);
            config->webview->startup_script = startup_script;
            break;
        }

        case HASH_CFG_WEBVIEW_JAVASCRIPT_ENABLED:
            if (config->webview)
                config->webview->javascript_enabled = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_AUTO_LOAD_IMAGES:
            if (config->webview)
                config->webview->auto_load_images = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_JS_CAN_OPEN_WINDOWS:
            if (config->webview)
                config->webview->javascript_can_open_windows = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_ENABLE_LOCAL_STORAGE:
            if (config->webview)
                config->webview->enable_local_storage = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_WEBVIEW_ENABLE_CONTEXT_MENU:
            if (config->webview)
                config->webview->enable_context_menu = !strcmp(val, "true") || !strcmp(val, "1");
            break;

        case HASH_CFG_PERM_FS_DOCUMENTS:
            if (config->permissions) config->permissions->fs_documents = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_DOWNLOADS:
            if (config->permissions) config->permissions->fs_downloads = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_DESKTOP:
            if (config->permissions) config->permissions->fs_desktop = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_PICTURES:
            if (config->permissions) config->permissions->fs_pictures = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_VIDEOS:
            if (config->permissions) config->permissions->fs_videos = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_MUSIC:
            if (config->permissions) config->permissions->fs_music = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_TEMP:
            if (config->permissions) config->permissions->fs_temp = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_HOME:
            if (config->permissions) config->permissions->fs_home = parse_scope_perm(val);
            break;

        case HASH_CFG_PERM_FS_ALLOW: 
        {
            static char fs_allow[2048];
            copy_str(fs_allow, sizeof(fs_allow), val);
            if (config->permissions) config->permissions->fs_allow = fs_allow;
            break;
        }

        case HASH_CFG_PERM_PROCESS:
            if (config->permissions) config->permissions->process = (strcmp(val, "true") == 0);
            break;

        case HASH_CFG_PERM_PROCESS_ALLOW: 
        {
            static char proc_allow[1024];
            copy_str(proc_allow, sizeof(proc_allow), val);
            if (config->permissions) config->permissions->process_allow = proc_allow;
            break;
        }
        case HASH_CFG_APP_SINGLE_INSTANCE:
            config->single_instance = (strcmp(val, "true") == 0);
            break;

        case HASH_CFG_APP_PROTOCOL: 
        {
            static char protocol[64];
            bool valid = (*val != '\0');
            for (const unsigned char *p = (const unsigned char *)val; *p; p++) 
            {
                if (!isalnum(*p) && *p != '+' && *p != '-' && *p != '.') { valid = false; break; }
            }
            if (valid) 
            {
                copy_str(protocol, sizeof(protocol), val);
                config->protocol = protocol;
            }
            break;
        }
        case HASH_CFG_APP_PLUGINS:
        {
            static char plugins[1024];
            if (copy_str(plugins, sizeof(plugins), val) == 0)
                config->plugins = plugins;
            break;
        }
        default:
            break;
    }
}

static void parse_line(char *line, app_config_t *config)
{
    char *key=NULL, *value=NULL;
    bool got_key=false;
    for(int i=0;line[i]!='\0';i++)
    {
        if(line[i]=='#' || line[i]=='\n')
        {
            line[i]='\0';
            break;
        }
        if(!got_key && line[i]=='=')
        {
            line[i]='\0';
            got_key=true;
            continue;
        }
        if(!got_key && key==NULL)
        {
            key = &line[i];
        }
        else if(got_key && value==NULL)
        {
            value = line + i;
        }
    }
    if(key!=NULL && value!=NULL)
    {
        make_changes(trim(key),trim(value),config);
    }
}

void vyom_config_load(app_config_t *config, const char *path)
{
    if(path==NULL) return;
    FILE *config_file = fopen(path,"r");
    if(config_file==NULL) return;
    char line[4096];
    while (fgets(line,sizeof(line),config_file)!=NULL)
    {
        parse_line(line,config);
    }
    fclose(config_file);
}

bool vyom_config_load_embedded(app_config_t *config)
{
    bool response = false;
    if (!config) return false;
    #ifdef _WIN32
        char exe_path[MAX_PATH];
        DWORD n = GetModuleFileNameA(NULL, exe_path, sizeof(exe_path));
        if (n == 0 || n >= sizeof(exe_path)) return false;
        FILE *f = fopen(exe_path, "rb");
    #elif defined(__APPLE__)
        char exe_path[4096];
        uint32_t size = sizeof(exe_path);
        if (_NSGetExecutablePath(exe_path, &size) != 0) return false;
        FILE *f = fopen(exe_path, "rb");
    #else
        FILE *f = fopen("/proc/self/exe", "rb");
    #endif
    if (!f) return false;

    if (fseek(f, 0, SEEK_END) != 0) goto fail_f;

    long total = ftell(f);

    if (total < 8) goto fail_f;

    if (fseek(f, total - 8, SEEK_SET) != 0) goto fail_f;
    uint8_t footer[8];

    if (fread(footer, 1, 8, f) != 8) goto fail_f;

    if (memcmp(footer + 4, "VYOM", 4) != 0) goto fail_f;

    uint32_t len =(uint32_t)footer[0] | ((uint32_t)footer[1] << 8) |
        ((uint32_t)footer[2] << 16) | ((uint32_t)footer[3] << 24);

    if (len == 0 || (long)len > total - 8) goto fail_f;

    if (fseek(f, total - 8 - (long)len, SEEK_SET) != 0) goto fail_f;

    char *buf = malloc((size_t)len + 1);
    if (!buf) goto fail_f;
    if (fread(buf, 1, len, f) != len) goto fail_buf;
    buf[len] = '\0';
    char *p = buf;
    while (*p) 
    {
        char line[4096];
        size_t i = 0;

        while (*p && *p != '\n') 
        {
            if (i < sizeof(line) - 1) line[i++] = *p;
            p++;
        }

        if (*p == '\n') p++;
        line[i] = '\0';
        if (i > 0 && line[i - 1] == '\r') line[i - 1] = '\0';

        if (i > 0) parse_line(line, config);
    }
    response = true;
    fail_buf:
    free(buf);
    fail_f:
    fclose(f);
    return response;
}

