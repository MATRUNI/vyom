#include "internal.h"
#include "platform.h"

void platform_dialog_message(const char *title, const char *message, const char *type)
{
    (void)type;
    android_call_void_2str("onDialogMessage", title, message);
}

bool platform_dialog_confirm(const char *title, const char *message)
{
    return android_call_bool_2str("onDialogConfirm", title, message);
}

char* platform_dialog_open_file(const char *title, const char *filter)
{
    (void)title;
    (void)filter;
    return NULL;
}

char* platform_dialog_save_file(const char *title, const char *filter, const char *default_name)
{
    (void)title;
    (void)filter;
    (void)default_name;
    return NULL;
}

char* platform_dialog_open_directory(const char *title)
{
    (void)title;
    return NULL;
}
