#include <jni.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "internal.h"
#include "ipc.h"
#include "platform.h"
#include "process.h"

struct ipc_reply {
    int req_id;
};

static JavaVM   *g_jvm          = NULL;
static jobject   g_activity     = NULL;
static jmethodID g_on_reply_mid = NULL;
static jmethodID g_on_event_mid = NULL;

// Runs automatically when Java calls System.loadLibrary("vyom")
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    g_jvm = vm;
    return JNI_VERSION_1_6;
}

// Gets a valid JNIEnv* for whichever thread we're currently on
JNIEnv* android_get_env(bool *did_attach)
{
    *did_attach = false;
    if (!g_jvm) return NULL;

    JNIEnv *env = NULL;
    jint st = (*g_jvm)->GetEnv(g_jvm, (void **)&env, JNI_VERSION_1_6);
    if (st == JNI_OK) return env;

    if (st == JNI_EDETACHED)
    {
#ifdef __ANDROID__
        if ((*g_jvm)->AttachCurrentThread(g_jvm, &env, NULL) == JNI_OK)
#else
        if ((*g_jvm)->AttachCurrentThread(g_jvm, (void **)&env, NULL) == JNI_OK)
#endif
        {
            *did_attach = true;
            return env;
        }
    }
    return NULL;
}

void android_detach_env(bool did_attach)
{
    if (did_attach && g_jvm)
        (*g_jvm)->DetachCurrentThread(g_jvm);
}

jobject android_get_activity(void)
{
    return g_activity;
}

void android_call_void(const char *name, const char *sig, ...)
{
    if (!g_activity) return;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, sig) : NULL;
    if (mid)
    {
        va_list args;
        va_start(args, sig);
        (*env)->CallVoidMethodV(env, g_activity, mid, args);
        va_end(args);
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
}

void android_call_void_str(const char *name, const char *arg)
{
    if (!g_activity) return;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, "(Ljava/lang/String;)V") : NULL;
    if (mid)
    {
        jstring jarg = (*env)->NewStringUTF(env, arg ? arg : "");
        if (jarg)
        {
            (*env)->CallVoidMethod(env, g_activity, mid, jarg);
            (*env)->DeleteLocalRef(env, jarg);
        }
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
}

void android_call_void_2str(const char *name, const char *a, const char *b)
{
    if (!g_activity) return;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, "(Ljava/lang/String;Ljava/lang/String;)V") : NULL;
    if (mid)
    {
        jstring ja = (*env)->NewStringUTF(env, a ? a : "");
        jstring jb = (*env)->NewStringUTF(env, b ? b : "");
        if (ja && jb) (*env)->CallVoidMethod(env, g_activity, mid, ja, jb);
        if (ja) (*env)->DeleteLocalRef(env, ja);
        if (jb) (*env)->DeleteLocalRef(env, jb);
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
}

bool android_call_bool_2str(const char *name, const char *a, const char *b)
{
    if (!g_activity) return false;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return false;

    bool res = false;
    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, "(Ljava/lang/String;Ljava/lang/String;)Z") : NULL;
    if (mid)
    {
        jstring ja = (*env)->NewStringUTF(env, a ? a : "");
        jstring jb = (*env)->NewStringUTF(env, b ? b : "");
        if (ja && jb) res = (*env)->CallBooleanMethod(env, g_activity, mid, ja, jb) == JNI_TRUE;
        if (ja) (*env)->DeleteLocalRef(env, ja);
        if (jb) (*env)->DeleteLocalRef(env, jb);
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return res;
}

bool android_call_bool(const char *name, const char *sig, ...)
{
    if (!g_activity) return false;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return false;

    bool res = false;
    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, sig) : NULL;
    if (mid)
    {
        va_list args;
        va_start(args, sig);
        res = (*env)->CallBooleanMethodV(env, g_activity, mid, args) == JNI_TRUE;
        va_end(args);
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return res;
}

char* android_call_string(const char *name, const char *sig, ...)
{
    if (!g_activity) return NULL;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return NULL;

    char *out = NULL;
    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, sig) : NULL;
    if (mid)
    {
        va_list args;
        va_start(args, sig);
        jstring jstr = (jstring)(*env)->CallObjectMethodV(env, g_activity, mid, args);
        va_end(args);
        if (jstr)
        {
            const char *utf8 = (*env)->GetStringUTFChars(env, jstr, NULL);
            if (utf8)
            {
                out = strdup(utf8);
                (*env)->ReleaseStringUTFChars(env, jstr, utf8);
            }
            (*env)->DeleteLocalRef(env, jstr);
        }
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return out;
}

char* android_call_string_2str(const char *name, const char *a, const char *b)
{
    if (!g_activity) return NULL;
    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return NULL;

    char *out = NULL;
    jclass cls = (*env)->GetObjectClass(env, g_activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, name, "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;") : NULL;
    if (mid)
    {
        jstring ja = (*env)->NewStringUTF(env, a ? a : "");
        jstring jb = (*env)->NewStringUTF(env, b ? b : "");
        if (ja && jb)
        {
            jstring jstr = (jstring)(*env)->CallObjectMethod(env, g_activity, mid, ja, jb);
            if (jstr)
            {
                const char *utf8 = (*env)->GetStringUTFChars(env, jstr, NULL);
                if (utf8)
                {
                    out = strdup(utf8);
                    (*env)->ReleaseStringUTFChars(env, jstr, utf8);
                }
                (*env)->DeleteLocalRef(env, jstr);
            }
        }
        if (ja) (*env)->DeleteLocalRef(env, ja);
        if (jb) (*env)->DeleteLocalRef(env, jb);
    }
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return out;
}

static void append_json_str(char *dst, size_t cap, size_t *pos, const char *s)
{
    if (*pos >= cap) return;
    dst[(*pos)++] = '"';
    if (s)
    {
        for (const char *p = s; *p && *pos + 2 < cap; p++)
        {
            if (*p == '"' || *p == '\\')
            {
                dst[(*pos)++] = '\\';
                dst[(*pos)++] = *p;
            }
            else if (*p == '\n') { dst[(*pos)++] = '\\'; dst[(*pos)++] = 'n'; }
            else if (*p == '\r') { dst[(*pos)++] = '\\'; dst[(*pos)++] = 'r'; }
            else if (*p == '\t') { dst[(*pos)++] = '\\'; dst[(*pos)++] = 't'; }
            else dst[(*pos)++] = *p;
        }
    }
    if (*pos < cap) dst[(*pos)++] = '"';
}

// 1. Java calls this in onCreate() to hand C the VyomActivity object and load vyom.conf
JNIEXPORT jstring JNICALL
Java_com_vyom_app_VyomActivity_nativeInit(JNIEnv *env, jobject thiz, jstring jConfigPath)
{
    if (g_activity)
        (*env)->DeleteGlobalRef(env, g_activity);

    g_activity = (*env)->NewGlobalRef(env, thiz);

    jclass cls = (*env)->GetObjectClass(env, thiz);
    g_on_reply_mid = (*env)->GetMethodID(env, cls, "onNativeReply", "(ILjava/lang/String;Z)V");
    g_on_event_mid = (*env)->GetMethodID(env, cls, "onNativeEvent", "(Ljava/lang/String;Ljava/lang/String;)V");
    (*env)->DeleteLocalRef(env, cls);

    window_config_t win_cfg = {
        .title = "Vyom",
        .width = 1200,
        .height = 800,
        .min_width = 600,
        .min_height = 400,
        .resizable = true,
        .decorations = false,
        .fullscreen = false
    };

    webview_config_t web_cfg = {
        .url = "https://app.localhost/",
        .user_agent = NULL,
        .developer_extras = false,
        .disable_web_security = true,
        .javascript_enabled = true,
        .auto_load_images = true,
        .enable_local_storage = true,
        .javascript_can_open_windows = false,
        .startup_script = NULL,
        .custom_css = NULL,
    };

    app_config_t app_cfg = {
        .window = &win_cfg,
        .webview = &web_cfg,
        .app_id = "com.vyom.app",
        .dist_dir = "./dist",
        .app_name = "Vyom"
    };

    if (jConfigPath)
    {
        const char *cfg_path = (*env)->GetStringUTFChars(env, jConfigPath, NULL);
        if (cfg_path)
        {
            vyom_config_load(&app_cfg, cfg_path);
            (*env)->ReleaseStringUTFChars(env, jConfigPath, cfg_path);
        }
    }

    char json[2048];
    size_t pos = 0;
    size_t cap = sizeof(json) - 1;

    pos += (size_t)snprintf(json + pos, cap - pos, "{\"title\":");
    append_json_str(json, cap, &pos, win_cfg.title ? win_cfg.title : "Vyom");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"fullscreen\":%s", win_cfg.fullscreen ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"devtools\":%s", web_cfg.developer_extras ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"javascript_enabled\":%s", web_cfg.javascript_enabled ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"enable_local_storage\":%s", web_cfg.enable_local_storage ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"url\":");
    append_json_str(json, cap, &pos, web_cfg.url ? web_cfg.url : "https://app.localhost/");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"user_agent\":");
    append_json_str(json, cap, &pos, web_cfg.user_agent ? web_cfg.user_agent : "");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"auto_load_images\":%s", web_cfg.auto_load_images ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"javascript_can_open_windows\":%s", web_cfg.javascript_can_open_windows ? "true" : "false");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"startup_script\":");
    append_json_str(json, cap, &pos, web_cfg.startup_script ? web_cfg.startup_script : "");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"custom_css\":");
    append_json_str(json, cap, &pos, web_cfg.custom_css ? web_cfg.custom_css : "");
    if (pos < cap) json[pos++] = '}';
    json[pos] = '\0';

    return (*env)->NewStringUTF(env, json);
}

// 2. Java calls this in onDestroy() to clean up processes/watchers/refs
JNIEXPORT void JNICALL
Java_com_vyom_app_VyomActivity_nativeDestroy(JNIEnv *env, jobject thiz)
{
    (void)thiz;
    platform_fs_watch_cleanup_all();
    process_cleanup_all();

    if (g_activity)
    {
        (*env)->DeleteGlobalRef(env, g_activity);
        g_activity = NULL;
    }
    g_on_reply_mid = NULL;
    g_on_event_mid = NULL;
}

// 3. Java forwards window.VyomAndroid.postMessage(id, cmd, argsJson) here
JNIEXPORT void JNICALL
Java_com_vyom_app_VyomActivity_nativeInvoke(JNIEnv *env, jobject thiz, int id, jstring jcmd, jstring jargs)
{
    (void)thiz;
    if (!jcmd) return;

    const char *cmd  = (*env)->GetStringUTFChars(env, jcmd, NULL);
    const char *args = jargs ? (*env)->GetStringUTFChars(env, jargs, NULL) : NULL;

    ipc_reply_t reply = { .req_id = (int)id };
    app_command_fn fn = lookup_command(cmd);
    if (fn)
        fn(args ? args : "{}", &reply);
    else
        ipc_reply_error(&reply, "Command not found");

    (*env)->ReleaseStringUTFChars(env, jcmd, cmd);
    
    if (jargs && args)
        (*env)->ReleaseStringUTFChars(env, jargs, args);
}

// 4. C -> Java replies & events
static void send_reply(int req_id, const char *msg, jboolean is_error)
{
    if (!g_activity || !g_on_reply_mid) return;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jstring jmsg = (*env)->NewStringUTF(env, msg ? msg : "");
    (*env)->CallVoidMethod(env, g_activity, g_on_reply_mid, (jint)req_id, jmsg, is_error);
    (*env)->DeleteLocalRef(env, jmsg);

    android_detach_env(attached);
}

void ipc_reply_send(ipc_reply_t *reply, const char *json_response)
{
    if (reply) send_reply(reply->req_id, json_response, JNI_FALSE);
}

void ipc_reply_error(ipc_reply_t *reply, const char *error_message)
{
    if (reply) send_reply(reply->req_id, error_message, JNI_TRUE);
}

ipc_reply_t* ipc_reply_retain(ipc_reply_t *reply)
{
    if (!reply) return NULL;
    ipc_reply_t *copy = malloc(sizeof(ipc_reply_t));
    if (copy) *copy = *reply;
    return copy;
}

void ipc_reply_release(ipc_reply_t *reply)
{
    free(reply);
}

void platform_dispatch_main(void (*fn)(void *ctx), void *ctx)
{
    if (fn) fn(ctx);
}

void platform_app_emit(const char *event, const char *json_data)
{
    if (!g_activity || !g_on_event_mid || !event) return;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return;

    jstring jev   = (*env)->NewStringUTF(env, event);
    jstring jdata = (*env)->NewStringUTF(env, (json_data && *json_data) ? json_data : "null");
    (*env)->CallVoidMethod(env, g_activity, g_on_event_mid, jev, jdata);
    (*env)->DeleteLocalRef(env, jev);
    (*env)->DeleteLocalRef(env, jdata);

    android_detach_env(attached);
}