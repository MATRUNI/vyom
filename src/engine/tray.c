#include "tray.h"
#include "json_util.h"
#include <string.h>
#include <stdlib.h>

#define MAX_TRAY_MENU_ITEMS 32

void handle_notification_send(const char *args, ipc_reply_t *reply)
{
    char title[256] = "Vyom";
    char body[1024] = "";
    char icon[256] = "";

    json_get_string(args, "title", title, sizeof(title));
    json_get_string(args, "body", body, sizeof(body));
    json_get_string(args, "icon", icon, sizeof(icon));

    platform_notification_send(title, body, icon);
    ipc_reply_send(reply, "{\"success\":true}");
}

void handle_tray_create(const char *args, ipc_reply_t *reply)
{
    char tooltip[256] = "Vyom";
    char icon[256] = "";

    json_get_string(args, "tooltip", tooltip, sizeof(tooltip));
    json_get_string(args, "icon", icon, sizeof(icon));

    platform_tray_create(tooltip, icon);
    ipc_reply_send(reply, "{\"success\":true}");
}

void handle_tray_set_tooltip(const char *args, ipc_reply_t *reply)
{
    char tooltip[256] = "";
    if (!json_get_string(args, "tooltip", tooltip, sizeof(tooltip)))
    {
        ipc_reply_error(reply, "Missing 'tooltip' argument");
        return;
    }

    platform_tray_set_tooltip(tooltip);
    ipc_reply_send(reply, "{\"success\":true}");
}

static const char* find_matching(const char *open, char open_ch, char close_ch)
{
    const char *q = open + 1;
    int depth = 1;
    bool in_str = false;
    while (*q && depth > 0)
    {
        if (*q == '"' && *(q - 1) != '\\') in_str = !in_str;
        else if (!in_str)
        {
            if (*q == open_ch) depth++;
            else if (*q == close_ch) depth--;
        }
        q++;
    }
    return (depth == 0) ? (q - 1) : NULL;
}

static int parse_subitems(const char *arr_start, const char *arr_end, tray_subitem_t *out, int max_count)
{
    int count = 0;
    const char *p = arr_start + 1;
    while (p < arr_end && count < max_count)
    {
        const char *obj_start = strchr(p, '{');
        if (!obj_start || obj_start >= arr_end) break;

        const char *obj_end = find_matching(obj_start, '{', '}');
        if (!obj_end || obj_end > arr_end) break;

        size_t len = (size_t)(obj_end - obj_start + 1);
        char buf[512];
        if (len < sizeof(buf))
        {
            memcpy(buf, obj_start, len);
            buf[len] = '\0';

            memset(&out[count], 0, sizeof(tray_subitem_t));
            out[count].separator = json_get_bool(buf, "separator", false);
            out[count].disabled  = json_get_bool(buf, "disabled", false);
            json_get_string(buf, "id", out[count].id, sizeof(out[count].id));
            json_get_string(buf, "label", out[count].label, sizeof(out[count].label));
            count++;
        }
        p = obj_end + 1;
    }
    return count;
}

void handle_tray_set_menu(const char *args, ipc_reply_t *reply)
{
    tray_menu_item_t *items = calloc(MAX_TRAY_MENU_ITEMS, sizeof(tray_menu_item_t));
    if (!items) { ipc_reply_error(reply, "Out of memory"); return; }
    int count = 0;

    const char *arr = strstr(args, "\"items\"");
    if (arr) arr = strchr(arr, '[');
    const char *arr_end = arr ? find_matching(arr, '[', ']') : NULL;

    if (arr && arr_end)
    {
        const char *p = arr + 1;
        while (p < arr_end && count < MAX_TRAY_MENU_ITEMS)
        {
            const char *obj_start = strchr(p, '{');
            if (!obj_start || obj_start >= arr_end) break;

            const char *obj_end = find_matching(obj_start, '{', '}');
            if (!obj_end || obj_end > arr_end) break;

            size_t obj_len = (size_t)(obj_end - obj_start + 1);
            char obj_buf[4096];
            if (obj_len < sizeof(obj_buf))
            {
                memcpy(obj_buf, obj_start, obj_len);
                obj_buf[obj_len] = '\0';

                char *ch_key = strstr(obj_buf, "\"children\"");
                if (ch_key)
                {
                    char *ch_start = strchr(ch_key, '[');
                    const char *ch_end = ch_start ? find_matching(ch_start, '[', ']') : NULL;
                    if (ch_start && ch_end)
                    {
                        items[count].child_count = parse_subitems(
                            ch_start, ch_end, items[count].children, TRAY_MAX_SUBITEMS);
                        memset(ch_start + 1, ' ', (size_t)(ch_end - ch_start - 1));
                    }
                }

                items[count].separator = json_get_bool(obj_buf, "separator", false);
                items[count].disabled  = json_get_bool(obj_buf, "disabled", false);
                json_get_string(obj_buf, "id", items[count].id, sizeof(items[count].id));
                json_get_string(obj_buf, "label", items[count].label, sizeof(items[count].label));
                count++;
            }
            p = obj_end + 1;
        }
    }

    platform_tray_set_menu(items, count);
    free(items);
    ipc_reply_send(reply, "{\"success\":true}");
}

void handle_tray_destroy(const char *args, ipc_reply_t *reply)
{
    (void)args;
    platform_tray_destroy();
    ipc_reply_send(reply, "{\"success\":true}");
}