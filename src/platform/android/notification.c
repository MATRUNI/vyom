#include "internal.h"
#include "platform.h"

void platform_notification_send(const char *title, const char *body, const char *icon)
{
    (void)icon;
    android_call_void_2str("onNotificationSend", title, body);
}
