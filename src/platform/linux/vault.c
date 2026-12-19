#include <fcntl.h>
#include <libsecret/secret.h>
#include "crypto.h" 
#include "platform.h"

bool platform_random_bytes(uint8_t *out, size_t len)
{
    int fd = open("/dev/urandom",O_RDONLY);
    if(fd<0)
    {
        perror("open");
        return false;
    }
    size_t got = 0;
    while(got<len)
    {
        ssize_t n = read(fd,out+got,len-got);
        if(n<=0)
        {
            if(errno==EINTR)
            continue;
            close(fd);
            return false;
        }
        got+=(size_t)n;
    }
    close(fd);
    return true;
}

static void bytes_to_hex(const uint8_t *in, size_t len, char *out) 
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) 
    {
        out[i * 2]     = hex[(in[i] >> 4) & 0x0F];
        out[i * 2 + 1] = hex[in[i] & 0x0F];
    }
    out[len * 2] = '\0';
}

static int hex_nibble(char c) 
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_to_bytes(const char *in, uint8_t *out, size_t out_len) 
{
    if (!in || strlen(in) != out_len * 2) return false;
    for (size_t i = 0; i < out_len; i++) 
    {
        int hi = hex_nibble(in[i * 2]);
        int lo = hex_nibble(in[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;

        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static const SecretSchema VYOM_VAULT_SCHEMA = {
    .name = "com.vyom.vault",
    .flags = SECRET_SCHEMA_NONE,
    .attributes = {
        { "app_id", SECRET_SCHEMA_ATTRIBUTE_STRING },
        { NULL, 0 }
    }
};

bool platform_vault_save_key(const char *app_id, const uint8_t key[32]) 
{
    if (!app_id || !key) return false;

    char hex[65];
    bytes_to_hex(key, 32, hex);

    char label[256];
    snprintf(label, sizeof(label), "Vyom Vault (%s)", app_id);

    GError *err = NULL;
    gboolean ok = secret_password_store_sync( &VYOM_VAULT_SCHEMA, SECRET_COLLECTION_DEFAULT, label, hex, NULL, &err, "app_id", app_id, NULL);

    crypto_wipe(hex, sizeof(hex)); // wipe hex key from stack RAM

    if (err) 
    {
        g_error_free(err);
        return false;
    }
    return ok == TRUE;
}

bool platform_vault_load_key(const char *app_id, uint8_t out_key[32]) 
{
    if (!app_id || !out_key) return false;

    GError *err = NULL;
    char *pw = secret_password_lookup_sync( &VYOM_VAULT_SCHEMA, NULL, &err, "app_id", app_id, NULL);

    if (err) 
    {
        g_error_free(err);
        if (pw) secret_password_free(pw);
        return false;
    }
    if (!pw) return false; // not found yet (first run)

    bool ok = hex_to_bytes(pw, out_key, 32);
    secret_password_free(pw); // libsecret securely wipes `pw`
    return ok;
}