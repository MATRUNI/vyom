#include "vault.h"
#include "crypto.h"
#include "json_util.h"
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
  #include <direct.h>
  #define VYOM_MKDIR(p) _mkdir(p)
#else
  #include <sys/stat.h>
  #define VYOM_MKDIR(p) mkdir((p), 0700)
#endif

typedef struct {
    char *key;
    char *val;
} vault_entry_t;

static vault_entry_t *g_entries = NULL;
static size_t         g_count   = 0;
static uint8_t        g_master_key[VYOM_VAULT_KEY_SIZE];
static char           g_vault_path[1024];
static bool           g_ready   = false;
static char           g_app_id[256] = "com.vyom.app";

static char* vault_strdup(const char *s)
{
    if (!s) return NULL;
    size_t len = strlen(s);
    char *copy = malloc(len + 1);
    if (copy) memcpy(copy, s, len + 1);
    return copy;
}

static void store_u32_le(uint8_t out[4], uint32_t v)
{
    out[0] = (uint8_t)(v);
    out[1] = (uint8_t)(v >> 8);
    out[2] = (uint8_t)(v >> 16);
    out[3] = (uint8_t)(v >> 24);
}

static uint32_t load_u32_le(const uint8_t in[4])
{
    return (uint32_t)in[0]
         | ((uint32_t)in[1] << 8)
         | ((uint32_t)in[2] << 16)
         | ((uint32_t)in[3] << 24);
}

static void free_entries(void)
{
    for (size_t i = 0; i < g_count; i++)
    {
        if (g_entries[i].key)
        {
            crypto_wipe(g_entries[i].key, strlen(g_entries[i].key));
            free(g_entries[i].key);
        }
        if (g_entries[i].val)
        {
            crypto_wipe(g_entries[i].val, strlen(g_entries[i].val));
            free(g_entries[i].val);
        }
    }
    free(g_entries);
    g_entries = NULL;
    g_count = 0;
}

static bool unpack_entries(const uint8_t *plain, size_t plain_len)
{
    if (plain_len < 4) return false;
    size_t pos = 0;
    uint32_t count = load_u32_le(plain + pos);
    pos += 4;

    if (count > 65536) return false;
    vault_entry_t *arr = count ? calloc(count, sizeof(vault_entry_t)) : NULL;
    if (count && !arr) return false;

    for (uint32_t i = 0; i < count; i++)
    {
        if (pos + 4 > plain_len) goto fail;
        uint32_t klen = load_u32_le(plain + pos);
        pos += 4;
        if (klen > plain_len - pos) goto fail;

        arr[i].key = malloc((size_t)klen + 1);
        if (!arr[i].key) goto fail;
        memcpy(arr[i].key, plain + pos, klen);
        arr[i].key[klen] = '\0';
        pos += klen;

        if (pos + 4 > plain_len) goto fail;
        uint32_t vlen = load_u32_le(plain + pos);
        pos += 4;
        if (vlen > plain_len - pos) goto fail;

        arr[i].val = malloc((size_t)vlen + 1);
        if (!arr[i].val) goto fail;
        memcpy(arr[i].val, plain + pos, vlen);
        arr[i].val[vlen] = '\0';
        pos += vlen;
    }

    free_entries();
    g_entries = arr;
    g_count = count;
    return true;

fail:
    for (uint32_t i = 0; i < count; i++)
    {
        free(arr[i].key);
        free(arr[i].val);
    }
    free(arr);
    return false;
}

static bool vault_save(void)
{
    if (!g_ready) return false;

    size_t plain_len = 4; // uint32 count
    for (size_t i = 0; i < g_count; i++)
    {
        plain_len += 4 + strlen(g_entries[i].key);
        plain_len += 4 + strlen(g_entries[i].val);
    }
    if (plain_len > VYOM_VAULT_MAX_BYTES) return false;

    uint8_t *plain = malloc(plain_len);
    uint8_t *cipher = malloc(plain_len);
    if (!plain || !cipher)
    {
        free(plain);
        free(cipher);
        return false;
    }

    size_t pos = 0;
    store_u32_le(plain + pos, (uint32_t)g_count);
    pos += 4;
    for (size_t i = 0; i < g_count; i++)
    {
        uint32_t klen = (uint32_t)strlen(g_entries[i].key);
        uint32_t vlen = (uint32_t)strlen(g_entries[i].val);
        store_u32_le(plain + pos, klen); pos += 4;
        memcpy(plain + pos, g_entries[i].key, klen); pos += klen;
        store_u32_le(plain + pos, vlen); pos += 4;
        memcpy(plain + pos, g_entries[i].val, vlen); pos += vlen;
    }

    uint8_t nonce[VYOM_VAULT_NONCE_SIZE];
    uint8_t mac[VYOM_VAULT_MAC_SIZE];
    if (!platform_random_bytes(nonce, sizeof(nonce)))
    {
        crypto_wipe(plain, plain_len);
        free(plain);
        free(cipher);
        return false;
    }

    crypto_aead_lock(cipher, mac, g_master_key, nonce,
                     (const uint8_t *)VYOM_VAULT_MAGIC, VYOM_VAULT_MAGIC_LEN,
                     plain, plain_len);
    crypto_wipe(plain, plain_len);
    free(plain);

    char tmp_path[1040];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_vault_path);

    FILE *fp = fopen(tmp_path, "wb");
    bool ok = false;
    if (fp)
    {
        ok = fwrite(VYOM_VAULT_MAGIC, 1, VYOM_VAULT_MAGIC_LEN, fp) == VYOM_VAULT_MAGIC_LEN
          && fwrite(nonce, 1, sizeof(nonce), fp) == sizeof(nonce)
          && fwrite(mac, 1, sizeof(mac), fp) == sizeof(mac)
          && fwrite(cipher, 1, plain_len, fp) == plain_len;
        fclose(fp);
        #ifdef _WIN32
            if (ok)
            {
                remove(g_vault_path);
                ok = (rename(tmp_path, g_vault_path) == 0);
            }
        #else
            if (ok) ok = (rename(tmp_path, g_vault_path) == 0);
        #endif
            if (!ok) remove(tmp_path);
    }

    free(cipher);
    return ok;
}

static bool vault_lazy_open(void)
{
    if (g_ready) return true;
    char *base = platform_path_get_special("localappdata");
    if (!base) base = platform_path_get_special("appdata");

    char dir_path[1000];
    if (base)
    {
        snprintf(dir_path, sizeof(dir_path), "%s/%s", base, g_app_id);
        VYOM_MKDIR(base);
        VYOM_MKDIR(dir_path);
        free(base);
    }
    else
    {
        snprintf(dir_path, sizeof(dir_path), ".");
    }
    snprintf(g_vault_path, sizeof(g_vault_path), "%s/vault.vyom", dir_path);

    if (!platform_vault_load_key(g_app_id, g_master_key))
    {
        if (!platform_random_bytes(g_master_key, sizeof(g_master_key)) ||
            !platform_vault_save_key(g_app_id, g_master_key))
        {
            crypto_wipe(g_master_key, sizeof(g_master_key));
            return false;
        }
    }

    g_ready = true;

    FILE *fp = fopen(g_vault_path, "rb");
    if (!fp) return true; // First run, no vault file yet

    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return false; }
    long file_size = ftell(fp);
    const long hdr_size = VYOM_VAULT_MAGIC_LEN + VYOM_VAULT_NONCE_SIZE + VYOM_VAULT_MAC_SIZE;
    if (file_size < hdr_size || file_size > hdr_size + VYOM_VAULT_MAX_BYTES)
    {
        fclose(fp);
        return false;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) { fclose(fp); return false; }
    uint8_t magic[VYOM_VAULT_MAGIC_LEN];
    uint8_t nonce[VYOM_VAULT_NONCE_SIZE];
    uint8_t mac[VYOM_VAULT_MAC_SIZE];

    if (fread(magic, 1, sizeof(magic), fp) != sizeof(magic) ||
        memcmp(magic, VYOM_VAULT_MAGIC, VYOM_VAULT_MAGIC_LEN) != 0 ||
        fread(nonce, 1, sizeof(nonce), fp) != sizeof(nonce) ||
        fread(mac, 1, sizeof(mac), fp) != sizeof(mac))
    {
        fclose(fp);
        return false;
    }

    size_t cipher_len = (size_t)(file_size - hdr_size);
    uint8_t *cipher = malloc(cipher_len);
    uint8_t *plain = malloc(cipher_len);
    if (!cipher || !plain)
    {
        free(cipher);
        free(plain);
        fclose(fp);
        return false;
    }

    bool ok = fread(cipher, 1, cipher_len, fp) == cipher_len;
    fclose(fp);

    if (ok)
    {
        int mismatch = crypto_aead_unlock(
            plain, mac, g_master_key, nonce,
            (const uint8_t *)VYOM_VAULT_MAGIC, VYOM_VAULT_MAGIC_LEN,
            cipher, cipher_len);
        ok = (mismatch == 0) && unpack_entries(plain, cipher_len);
    }

    crypto_wipe(plain, cipher_len);
    free(cipher);
    free(plain);
    return ok;
}

void vault_shutdown(void)
{
    free_entries();
    crypto_wipe(g_master_key, sizeof(g_master_key));
    g_ready = false;
}

bool vault_set(const char *key, const char *value)
{
    if (!vault_lazy_open() || !key || !*key || !value) return false;

    for (size_t i = 0; i < g_count; i++)
    {
        if (strcmp(g_entries[i].key, key) == 0)
        {
            char *next = vault_strdup(value);
            if (!next) return false;
            crypto_wipe(g_entries[i].val, strlen(g_entries[i].val));
            free(g_entries[i].val);
            g_entries[i].val = next;
            return vault_save();
        }
    }

    vault_entry_t *grown = realloc(g_entries, (g_count + 1) * sizeof(vault_entry_t));
    if (!grown) return false;
    g_entries = grown;

    g_entries[g_count].key = vault_strdup(key);
    g_entries[g_count].val = vault_strdup(value);
    if (!g_entries[g_count].key || !g_entries[g_count].val)
    {
        free(g_entries[g_count].key);
        free(g_entries[g_count].val);
        return false;
    }
    g_count++;
    return vault_save();
}

char* vault_get(const char *key)
{
    if (!vault_lazy_open() || !key || !*key) return NULL;
    for (size_t i = 0; i < g_count; i++)
    {
        if (strcmp(g_entries[i].key, key) == 0)
            return vault_strdup(g_entries[i].val);
    }
    return NULL;
}

bool vault_remove(const char *key)
{
    if (!vault_lazy_open() || !key || !*key) return false;
    for (size_t i = 0; i < g_count; i++)
    {
        if (strcmp(g_entries[i].key, key) == 0)
        {
            crypto_wipe(g_entries[i].key, strlen(g_entries[i].key));
            crypto_wipe(g_entries[i].val, strlen(g_entries[i].val));
            free(g_entries[i].key);
            free(g_entries[i].val);
            if (i + 1 < g_count)
                memmove(&g_entries[i], &g_entries[i + 1], (g_count - i - 1) * sizeof(vault_entry_t));
            g_count--;
            return vault_save();
        }
    }
    return false;
}

static size_t json_escape_append(char *dst, size_t cap, size_t pos, const char *s)
{
    if (pos < cap) dst[pos++] = '"';
    for (const char *p = s; p && *p && pos + 2 < cap; p++)
    {
        if (*p == '"' || *p == '\\') { dst[pos++] = '\\'; dst[pos++] = *p; }
        else if (*p == '\n') { dst[pos++] = '\\'; dst[pos++] = 'n'; }
        else if (*p == '\r') { dst[pos++] = '\\'; dst[pos++] = 'r'; }
        else if (*p == '\t') { dst[pos++] = '\\'; dst[pos++] = 't'; }
        else dst[pos++] = *p;
    }
    if (pos < cap) dst[pos++] = '"';
    return pos;
}

char* vault_keys_json(void)
{
    if (!vault_lazy_open()) return vault_strdup("[]");
    size_t cap = 16;
    for (size_t i = 0; i < g_count; i++)
        cap += strlen(g_entries[i].key) * 2 + 4;

    char *out = malloc(cap);
    if (!out) return NULL;

    size_t pos = 0;
    out[pos++] = '[';
    for (size_t i = 0; i < g_count; i++)
    {
        if (i > 0 && pos < cap) out[pos++] = ',';
        pos = json_escape_append(out, cap - 2, pos, g_entries[i].key);
    }
    out[pos++] = ']';
    out[pos] = '\0';
    return out;
}

bool vault_clear(void)
{
    if (!vault_lazy_open()) return false;
    free_entries();
    return vault_save();
}

/* ==========================================================================
 * IPC Handlers
 * ========================================================================== */

bool vault_init(const char *app_id)
{
    vault_shutdown();
    const char *id = (app_id && *app_id) ? app_id : "com.vyom.app";
    snprintf(g_app_id, sizeof(g_app_id), "%s", id);
    return true;
}

void handle_vault_set(const char *args, ipc_reply_t *reply)
{
    char key[256] = {0};
    if (!json_get_string(args, "key", key, sizeof(key)) || !*key)
    {
        ipc_reply_error(reply, "Missing vault key");
        return;
    }

    char *val = malloc(65536);
    if (!val) { ipc_reply_error(reply, "Out of memory"); return; }
    if (!json_get_string(args, "value", val, 65536))
    {
        free(val);
        ipc_reply_error(reply, "Missing vault value");
        return;
    }

    bool ok = vault_set(key, val);
    crypto_wipe(val, 65536);
    free(val);

    if (ok) ipc_reply_send(reply, "{\"ok\":true}");
    else    ipc_reply_error(reply, "Vault write failed");
}

void handle_vault_get(const char *args, ipc_reply_t *reply)
{
    char key[256] = {0};
    if (!json_get_string(args, "key", key, sizeof(key)) || !*key)
    {
        ipc_reply_error(reply, "Missing vault key");
        return;
    }

    char *val = vault_get(key);
    if (!val)
    {
        ipc_reply_send(reply, "{\"value\":null}");
        return;
    }

    size_t vlen = strlen(val);
    size_t cap = vlen * 2 + 32;
    char *json = malloc(cap);
    if (!json)
    {
        crypto_wipe(val, vlen);
        free(val);
        ipc_reply_error(reply, "Out of memory");
        return;
    }

    size_t pos = (size_t)snprintf(json, cap, "{\"value\":");
    pos = json_escape_append(json, cap - 2, pos, val);
    json[pos++] = '}';
    json[pos] = '\0';

    ipc_reply_send(reply, json);
    crypto_wipe(val, vlen);
    crypto_wipe(json, cap);
    free(val);
    free(json);
}

void handle_vault_remove(const char *args, ipc_reply_t *reply)
{
    char key[256] = {0};
    if (!json_get_string(args, "key", key, sizeof(key)) || !*key)
    {
        ipc_reply_error(reply, "Missing vault key");
        return;
    }
    bool removed = vault_remove(key);
    ipc_reply_send(reply, removed ? "{\"removed\":true}" : "{\"removed\":false}");
}

void handle_vault_keys(const char *args, ipc_reply_t *reply)
{
    (void)args;
    char *keys = vault_keys_json();
    if (!keys) { ipc_reply_error(reply, "Out of memory"); return; }

    size_t cap = strlen(keys) + 16;
    char *json = malloc(cap);
    if (!json) { free(keys); ipc_reply_error(reply, "Out of memory"); return; }

    snprintf(json, cap, "{\"keys\":%s}", keys);
    ipc_reply_send(reply, json);
    free(keys);
    free(json);
}

void handle_vault_clear(const char *args, ipc_reply_t *reply)
{
    (void)args;
    if (vault_clear()) ipc_reply_send(reply, "{\"cleared\":true}");
    else               ipc_reply_error(reply, "Vault clear failed");
}
