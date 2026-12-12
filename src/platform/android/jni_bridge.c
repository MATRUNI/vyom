#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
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
        .url = "https://app.localhost/index.html",
        .user_agent = NULL,
        .developer_extras = false,
        .disable_web_security = true,
        .javascript_enabled = true,
        .auto_load_images = true,
        .enable_local_storage = true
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
    append_json_str(json, cap, &pos, web_cfg.url ? web_cfg.url : "https://app.localhost/index.html");
    pos += (size_t)snprintf(json + pos, cap - pos, ",\"user_agent\":");
    append_json_str(json, cap, &pos, web_cfg.user_agent ? web_cfg.user_agent : "");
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