#include "platform.h"

#include <windows.h>
#include <bcrypt.h>
#include <wincred.h>
#include <string.h>

bool platform_random_bytes(uint8_t *out, size_t len)
{
    if (!out || len == 0) return len == 0;
    NTSTATUS status = BCryptGenRandom(NULL, (PUCHAR)out, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    return BCRYPT_SUCCESS(status);
}

static bool make_target_name(const char *app_id, wchar_t *out, size_t out_cap)
{
    static const wchar_t prefix[] = L"VyomVault/";
    const size_t prefix_len = 10;
    if (!app_id || out_cap <= prefix_len + 1) return false;

    memcpy(out, prefix, prefix_len * sizeof(wchar_t));
    int n = MultiByteToWideChar(CP_UTF8, 0, app_id, -1,out + prefix_len, (int)(out_cap - prefix_len));
    return n > 0;
}

bool platform_vault_save_key(const char *app_id, const uint8_t key[32])
{
    if (!app_id || !key) return false;

    wchar_t target[300];
    if (!make_target_name(app_id, target, 300)) return false;

    CREDENTIALW cred = {0};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target;
    cred.CredentialBlobSize = 32;
    cred.CredentialBlob = (LPBYTE)key;
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = L"vyom";

    return CredWriteW(&cred, 0) == TRUE;
}

bool platform_vault_load_key(const char *app_id, uint8_t out_key[32])
{
    if (!app_id || !out_key) return false;

    wchar_t target[300];
    if (!make_target_name(app_id, target, 300)) return false;

    PCREDENTIALW cred = NULL;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &cred) || !cred) return false;

    bool ok = (cred->CredentialBlobSize == 32 && cred->CredentialBlob != NULL);

    if (ok) memcpy(out_key, cred->CredentialBlob, 32);

    CredFree(cred);
    return ok;
}