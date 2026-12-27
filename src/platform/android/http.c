#include "internal.h"
#include "http.h"
#include <stdlib.h>
#include <string.h>

static char* jstr_to_cstr(JNIEnv *env, jstring js)
{
    if (!js) return NULL;
    const char *utf = (*env)->GetStringUTFChars(env, js, NULL);
    char *copy = utf ? strdup(utf) : NULL;
    if (utf) (*env)->ReleaseStringUTFChars(env, js, utf);
    return copy;
}

bool platform_http_request(
    const char *method,
    const char *url,
    const char *headers_json,
    const char *body,
    int         timeout_ms,
    vyom_http_response_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    jobject act = android_get_activity();
    if (!act) { out->error = strdup("No active Android activity"); return false; }

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) { out->error = strdup("JNIEnv unavailable"); return false; }

    jclass cls = (*env)->GetObjectClass(env, act);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, "onHttpRequest",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)[Ljava/lang/String;") : NULL;
    if (!mid)
    {
        if (cls) (*env)->DeleteLocalRef(env, cls);
        android_detach_env(attached);
        out->error = strdup("onHttpRequest not found");
        return false;
    }

    jstring jMethod = (*env)->NewStringUTF(env, method ? method : "GET");
    jstring jUrl    = (*env)->NewStringUTF(env, url ? url : "");
    jstring jHdrs   = (*env)->NewStringUTF(env, headers_json ? headers_json : "{}");
    jstring jBody   = body ? (*env)->NewStringUTF(env, body) : NULL;

    jobjectArray arr = (jobjectArray)(*env)->CallObjectMethod(env, act, mid, jMethod, jUrl, jHdrs, jBody, (jint)timeout_ms);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);

    if (arr && (*env)->GetArrayLength(env, arr) >= 5)
    {
        jstring jStatus = (jstring)(*env)->GetObjectArrayElement(env, arr, 0);
        jstring jDur    = (jstring)(*env)->GetObjectArrayElement(env, arr, 1);
        jstring jRespH  = (jstring)(*env)->GetObjectArrayElement(env, arr, 2);
        jstring jRespB  = (jstring)(*env)->GetObjectArrayElement(env, arr, 3);
        jstring jErr    = (jstring)(*env)->GetObjectArrayElement(env, arr, 4);

        char *sStr = jstr_to_cstr(env, jStatus);
        char *dStr = jstr_to_cstr(env, jDur);
        if (sStr) { out->status = atoi(sStr); free(sStr); }
        if (dStr) { out->duration_ms = (uint64_t)strtoull(dStr, NULL, 10); free(dStr); }
        out->headers_json = jstr_to_cstr(env, jRespH);
        out->body = jstr_to_cstr(env, jRespB);
        out->body_len = out->body ? strlen(out->body) : 0;
        out->error = jstr_to_cstr(env, jErr);
        if (out->error && !*out->error) { free(out->error); out->error = NULL; }

        if (jStatus) (*env)->DeleteLocalRef(env, jStatus);
        if (jDur)    (*env)->DeleteLocalRef(env, jDur);
        if (jRespH)  (*env)->DeleteLocalRef(env, jRespH);
        if (jRespB)  (*env)->DeleteLocalRef(env, jRespB);
        if (jErr)    (*env)->DeleteLocalRef(env, jErr);
    }
    if (arr) (*env)->DeleteLocalRef(env, arr);
    if (jMethod) (*env)->DeleteLocalRef(env, jMethod);
    if (jUrl)    (*env)->DeleteLocalRef(env, jUrl);
    if (jHdrs)   (*env)->DeleteLocalRef(env, jHdrs);
    if (jBody)   (*env)->DeleteLocalRef(env, jBody);
    (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return out->error == NULL;
}
