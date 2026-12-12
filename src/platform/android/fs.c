#include "internal.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>

static char* call_activity_dir(const char *method_name)
{
    jobject act = android_get_activity();
    if (!act) return NULL;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return NULL;

    char *out = NULL;
    jclass act_cls = (*env)->GetObjectClass(env, act);
    jmethodID dir_mid = (*env)->GetMethodID(env, act_cls, method_name, "()Ljava/io/File;");
    if (dir_mid)
    {
        jobject file_obj = (*env)->CallObjectMethod(env, act, dir_mid);
        if (file_obj)
        {
            jclass file_cls = (*env)->GetObjectClass(env, file_obj);
            jmethodID path_mid = (*env)->GetMethodID(env, file_cls, "getAbsolutePath", "()Ljava/lang/String;");
            if (path_mid)
            {
                jstring jpath = (jstring)(*env)->CallObjectMethod(env, file_obj, path_mid);
                if (jpath)
                {
                    const char *utf8 = (*env)->GetStringUTFChars(env, jpath, NULL);
                    if (utf8)
                    {
                        out = strdup(utf8);
                        (*env)->ReleaseStringUTFChars(env, jpath, utf8);
                    }
                    (*env)->DeleteLocalRef(env, jpath);
                }
            }
            (*env)->DeleteLocalRef(env, file_cls);
            (*env)->DeleteLocalRef(env, file_obj);
        }
    }
    (*env)->DeleteLocalRef(env, act_cls);
    android_detach_env(attached);
    return out;
}

char* platform_path_get_special(const char *name)
{
    if (!name) return NULL;
    if (strcasecmp(name, "temp") == 0 || strcasecmp(name, "tmp") == 0)
        return call_activity_dir("getCacheDir");

    // home, user, appdata, localappdata, desktop, documents, downloads
    return call_activity_dir("getFilesDir");
}

char* platform_fs_get_drives(void)
{
    static char json[1024];
    char *root = call_activity_dir("getFilesDir");
    if (!root) return "[]";

    unsigned long long total = 0, free_b = 0;
    struct statvfs st;
    if (statvfs(root, &st) == 0)
    {
        total = (unsigned long long)st.f_blocks * st.f_frsize;
        free_b = (unsigned long long)st.f_bavail * st.f_frsize;
    }

    snprintf(json, sizeof(json),
             "[{\"mount\":\"%s\",\"type\":\"internal\",\"total\":%llu,\"free\":%llu}]",
             root, total, free_b);
    free(root);
    return json;
}
