#import "platform.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include <string.h>

bool platform_random_bytes(uint8_t *out, size_t len) {
    if (!out || len == 0) return len == 0;
    return SecRandomCopyBytes(kSecRandomDefault, len, out) == errSecSuccess;
}

bool platform_vault_save_key(const char *app_id, const uint8_t key[32]) {
    if (!app_id || !key) return false;
    @autoreleasepool {
        NSString *account = [NSString stringWithUTF8String:app_id];
        NSData *data = [NSData dataWithBytes:key length:32];
        if (!account || !data) return false;

        NSDictionary *query = @{
            (__bridge id)kSecClass:       (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: @"com.vyom.vault",
            (__bridge id)kSecAttrAccount: account
        };
        NSDictionary *update = @{
            (__bridge id)kSecValueData: data
        };

        OSStatus status = SecItemUpdate((__bridge CFDictionaryRef)query,
                                        (__bridge CFDictionaryRef)update);
        if (status == errSecItemNotFound) {
            NSMutableDictionary *addQuery = [query mutableCopy];
            addQuery[(__bridge id)kSecValueData] = data;
            addQuery[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleAfterFirstUnlock;
            status = SecItemAdd((__bridge CFDictionaryRef)addQuery, NULL);
        }
        return status == errSecSuccess;
    }
}

bool platform_vault_load_key(const char *app_id, uint8_t out_key[32]) {
    if (!app_id || !out_key) return false;
    @autoreleasepool {
        NSString *account = [NSString stringWithUTF8String:app_id];
        if (!account) return false;

        NSDictionary *query = @{
            (__bridge id)kSecClass:       (__bridge id)kSecClassGenericPassword,
            (__bridge id)kSecAttrService: @"com.vyom.vault",
            (__bridge id)kSecAttrAccount: account,
            (__bridge id)kSecReturnData:  @YES,
            (__bridge id)kSecMatchLimit:  (__bridge id)kSecMatchLimitOne
        };

        CFTypeRef result = NULL;
        OSStatus status = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
        if (status != errSecSuccess || !result) return false;

        NSData *data = (__bridge_transfer NSData *)result;
        if (data.length != 32) return false;
        memcpy(out_key, data.bytes, 32);
        return true;
    }
}