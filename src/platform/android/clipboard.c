#include "internal.h"
#include "platform.h"

void platform_clipboard_write_text(const char *t)
{
    android_call_void_str("onClipboardWrite", t);
}

char* platform_clipboard_read_text(void)
{
    return android_call_string("onClipboardRead", "()Ljava/lang/String;");
}

void platform_clipboard_clear(void)
{
    android_call_void("onClipboardClear", "()V");
}

bool platform_clipboard_has_text(void)
{
    return android_call_bool("onClipboardHasText", "()Z");
}