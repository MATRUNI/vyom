#ifndef VYOM_VAULT_H
#define VYOM_VAULT_H

#include "ipc.h"
#include <stdbool.h>
#include <stddef.h>

#define VYOM_VAULT_KEY_SIZE   32
#define VYOM_VAULT_NONCE_SIZE 24
#define VYOM_VAULT_MAC_SIZE   16
#define VYOM_VAULT_MAGIC      "VYOMV1"
#define VYOM_VAULT_MAGIC_LEN  6
#define VYOM_VAULT_MAX_BYTES  (1024 * 1024) // 1 MB max vault payload

bool  vault_init(const char *app_id);
void  vault_shutdown(void);

bool  vault_set(const char *key, const char *value);
char* vault_get(const char *key);       // Caller frees
bool  vault_remove(const char *key);
char* vault_keys_json(void);            // Caller frees; returns "[]" or ["k1","k2"]
bool  vault_clear(void);

void handle_vault_set(const char *args, ipc_reply_t *reply);
void handle_vault_get(const char *args, ipc_reply_t *reply);
void handle_vault_remove(const char *args, ipc_reply_t *reply);
void handle_vault_keys(const char *args, ipc_reply_t *reply);
void handle_vault_clear(const char *args, ipc_reply_t *reply);

#endif
