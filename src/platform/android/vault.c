#include "platform.h"
#include "crypto.h"
#include "internal.h"

#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

bool platform_random_bytes(uint8_t *out, size_t len) {
    if (!out || len == 0) return len == 0;
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0) return false;

    size_t total = 0;
    while (total < len) {
        ssize_t n = read(fd, out + total, len - total);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return false;
        }
        if (n == 0) {
            close(fd);
            return false;
        }
        total += (size_t)n;
    }
    close(fd);
    return true;
}

static void bytes_to_hex(const uint8_t *in, size_t len, char *out) {
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[i * 2]     = hex[(in[i] >> 4) & 0x0F];
        out[i * 2 + 1] = hex[in[i] & 0x0F];
    }
    out[len * 2] = '\0';
}

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_to_bytes(const char *in, uint8_t *out, size_t out_len) {
    if (!in || strlen(in) != out_len * 2) return false;
    for (size_t i = 0; i < out_len; i++) {
        int hi = hex_nibble(in[i * 2]);
        int lo = hex_nibble(in[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

bool platform_vault_save_key(const char *app_id, const uint8_t key[32]) {
    if (!app_id || !key) return false;
    char hex[65];
    bytes_to_hex(key, 32, hex);
    bool ok = android_call_bool_2str("vaultSaveKey", app_id, hex);
    crypto_wipe(hex, sizeof(hex));
    return ok;
}

bool platform_vault_load_key(const char *app_id, uint8_t out_key[32]) {
    jobject activity = android_get_activity();
    if (!activity || !app_id || !out_key) return false;

    bool attached = false;
    JNIEnv *env = android_get_env(&attached);
    if (!env) return false;

    bool ok = false;
    jclass cls = (*env)->GetObjectClass(env, activity);
    jmethodID mid = cls ? (*env)->GetMethodID(env, cls, "vaultLoadKey",
                                              "(Ljava/lang/String;)Ljava/lang/String;") : NULL;
    jstring japp = (*env)->NewStringUTF(env, app_id);
    if (mid && japp) {
        jstring jhex = (jstring)(*env)->CallObjectMethod(env, activity, mid, japp);
        if (jhex) {
            const char *utf8 = (*env)->GetStringUTFChars(env, jhex, NULL);
            if (utf8) {
                ok = hex_to_bytes(utf8, out_key, 32);
                (*env)->ReleaseStringUTFChars(env, jhex, utf8);
            }
            (*env)->DeleteLocalRef(env, jhex);
        }
    }
    if (japp) (*env)->DeleteLocalRef(env, japp);
    if (cls) (*env)->DeleteLocalRef(env, cls);
    android_detach_env(attached);
    return ok;
}