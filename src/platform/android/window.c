#include "internal.h"
#include "platform.h"
#include <stdio.h>

void platform_window_set_title(const char *title)
{
    android_call_void_str("onWindowSetTitle", title);
}

void platform_window_close(void)
{
    android_call_void("onWindowClose", "()V");
}

void platform_window_minimize(void)
{
    android_call_void("onWindowMinimize", "()V");
}

void platform_window_get_size(int *width, int *height)
{
    if (!width || !height) return;
    *width = 0;
    *height = 0;

    jobject act = android_get_activity();
    if (!act) return;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, "onWindowGetSize", "()[I") : NULL;
    if (mid)
    {
        jintArray result = (jintArray)(*env)->CallObjectMethod(env, act, mid);
        if (result)
        {
            if ((*env)->GetArrayLength(env, result) >= 2)
            {
                jint values[2];
                (*env)->GetIntArrayRegion(env, result, 0, 2, values);
                if (!(*env)->ExceptionCheck(env))
                {
                    *width = (int)values[0];
                    *height = (int)values[1];
                }
                else
                {
                    (*env)->ExceptionClear(env);
                }
            }
            (*env)->DeleteLocalRef(env, result);
        }
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
}

// Desktop-only window operations (no-ops on mobile)
void platform_window_toggle_maximize(void) {}
void platform_window_start_drag(void) {}
void platform_window_start_resize(const char *edge) { (void)edge; }
void platform_window_set_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_position(int x, int y) { (void)x; (void)y; }
void platform_window_get_position(int *x, int *y) { if (x) *x = 0; if (y) *y = 0; }
void platform_window_center(void) {}
void platform_window_set_always_on_top(bool b) { (void)b; }
void platform_window_set_resizable(bool b) { (void)b; }
void platform_window_set_min_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_max_size(int w, int h) { (void)w; (void)h; }
bool platform_window_is_maximized(void) { return false; }
bool platform_window_is_minimized(void) { return false; }
void platform_window_set_fullscreen(bool b) { (void)b; }
bool platform_window_is_fullscreen(void) { return false; }
void platform_window_set_focus(void) {}
void platform_window_request_user_attention(bool b) { (void)b; }
int platform_window_get_monitors(char *out_json, int max_len) {
    if (!out_json || max_len < 16) return 0;
    return snprintf(out_json, (size_t)max_len, "{\"monitors\":[]}");
}