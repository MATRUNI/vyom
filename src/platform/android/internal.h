#ifndef ANDROID_INTERNAL_H
#define ANDROID_INTERNAL_H

#include <jni.h>
#include <stdbool.h>

JNIEnv* android_get_env(bool *did_attach);
void    android_detach_env(bool did_attach);
jobject android_get_activity(void);

#endif
