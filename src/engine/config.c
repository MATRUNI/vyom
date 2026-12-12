#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void make_changes(char *key, char *val, app_config_t *config)
{
    if (!key || !val || !config)
        return;

    switch (wyhash32(key))
    {
        case HASH_CFG_APP_NAME: {
            static char app_name[256];
            copy_str(app_name, sizeof(app_name), val);
            config->app_name = app_name;
            break;
        }

        case HASH_CFG_APP_ID: {
            static char app_id[256];
            copy_str(app_id, sizeof(app_id), val);
            config->app_id = app_id;
            break;
        }

        case HASH_CFG_APP_DIST_DIR: {
            static char dist_dir[256];
            copy_str(dist_dir, sizeof(dist_dir), val);
            config->dist_dir = dist_dir;
            break;
        }

        case HASH_CFG_WINDOW_TITLE: {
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

        case HASH_CFG_WEBVIEW_URL: {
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

        default:
            break;
    }
}

void vyom_config_load(app_config_t *config, const char *path)
{
    if(path==NULL) return;
    FILE *config_file = fopen(path,"r");
    if(config_file==NULL) return;
    char line[256];
    while (fgets(line,sizeof(line),config_file)!=NULL)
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
    fclose(config_file);
}
