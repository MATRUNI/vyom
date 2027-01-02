#ifndef ANDROID_INTERNAL_H
#define ANDROID_INTERNAL_H

#include <jni.h>
#include <stdbool.h>

JNIEnv* android_get_env(bool *did_attach);
void    android_detach_env(bool did_attach);
jobject android_get_activity(void);

void    android_call_void(const char *name, const char *sig, ...);
void    android_call_void_str(const char *name, const char *arg);
void    android_call_void_2str(const char *name, const char *a, const char *b);
bool    android_call_bool(const char *name, const char *sig, ...);
bool    android_call_bool_2str(const char *name, const char *a, const char *b);
char*   android_call_string(const char *name, const char *sig, ...);
char*   android_call_string_2str(const char *name, const char *a, const char *b);

#endif
