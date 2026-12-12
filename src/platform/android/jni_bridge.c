#include <jni.h>
#include <stdbool.h>
#include <stddef.h>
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
static JNIEnv* get_jni_env(bool *did_attach)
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

// 1. Java calls this in onCreate() to hand C the VyomActivity object
JNIEXPORT void JNICALL
Java_com_vyom_app_VyomActivity_nativeInit(JNIEnv *env, jobject thiz)
{
    if (g_activity)
        (*env)->DeleteGlobalRef(env, g_activity);

    g_activity = (*env)->NewGlobalRef(env, thiz);

    jclass cls = (*env)->GetObjectClass(env, thiz);
    g_on_reply_mid = (*env)->GetMethodID(env, cls, "onNativeReply", "(ILjava/lang/String;Z)V");
    g_on_event_mid = (*env)->GetMethodID(env, cls, "onNativeEvent", "(Ljava/lang/String;Ljava/lang/String;)V");
    (*env)->DeleteLocalRef(env, cls);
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
    JNIEnv *env = get_jni_env(&attached);
    if (!env) return;

    jstring jmsg = (*env)->NewStringUTF(env, msg ? msg : "");
    (*env)->CallVoidMethod(env, g_activity, g_on_reply_mid, (jint)req_id, jmsg, is_error);
    (*env)->DeleteLocalRef(env, jmsg);

    if (attached) (*g_jvm)->DetachCurrentThread(g_jvm);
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
    JNIEnv *env = get_jni_env(&attached);
    if (!env) return;

    jstring jev   = (*env)->NewStringUTF(env, event);
    jstring jdata = (*env)->NewStringUTF(env, (json_data && *json_data) ? json_data : "null");
    (*env)->CallVoidMethod(env, g_activity, g_on_event_mid, jev, jdata);
    (*env)->DeleteLocalRef(env, jev);
    (*env)->DeleteLocalRef(env, jdata);

    if (attached) (*g_jvm)->DetachCurrentThread(g_jvm);
}