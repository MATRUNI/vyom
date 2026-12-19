#include "platform.h"
#include <bcrypt.h>
#include <windows.h>

bool platform_random_bytes(uint8_t *out, size_t len)
{
    NTSTATUS status = BCryptGenRandom(NULL,(PUCHAR)out,(ULONG)len,BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if(!BCRYPT_SUCCESS(status))
    {
        return false;
    }
    return true;
}
bool platform_vault_load_key(const char *app_id, uint8_t out_key[32]);
bool platform_vault_save_key(const char *app_id, const uint8_t key[32]);