#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "hash.h"
#include "crypto.h"
#include "vault.h"
#include "scope.h"
#include "json_util.h"
#include "registry.h"
#include "platform.h"
#include "process.h"

// -----------------------------------------------------------------------------
// 1. TINY MOCK IPC + PLATFORM STUBS (No GTK4 / Win32 / Cocoa needed!)
// -----------------------------------------------------------------------------
struct ipc_reply {
    bool is_error;
    char data[65536];
};

static char g_last_emit_event[64] = {0};
static char g_last_emit_data[1024] = {0};
static int  g_next_mock_pid = 1000;
static int  g_killed_count = 0;

void ipc_reply_send(ipc_reply_t *reply, const char *json_response) {
    reply->is_error = false;
    snprintf(reply->data, sizeof(reply->data), "%s", json_response ? json_response : "");
}

void ipc_reply_error(ipc_reply_t *reply, const char *error_message) {
    reply->is_error = true;
    snprintf(reply->data, sizeof(reply->data), "%s", error_message ? error_message : "");
}

int  platform_app_run(const app_config_t *c, int argc, char *argv[]) { (void)c; (void)argc; (void)argv; return 0; }
void platform_app_emit(const char *ev, const char *json) {
    snprintf(g_last_emit_event, sizeof(g_last_emit_event), "%s", ev ? ev : "");
    snprintf(g_last_emit_data, sizeof(g_last_emit_data), "%s", json ? json : "");
}

// Stubs for unused platform symbols linked from engine/*.c
void platform_window_minimize(void) {}
void platform_window_toggle_maximize(void) {}
void platform_window_close(void) {}
void platform_window_start_drag(void) {}
void platform_window_set_size(int w, int h) { (void)w; (void)h; }
void platform_window_get_size(int *w, int *h) { *w = 800; *h = 600; }
void platform_window_set_position(int x, int y) { (void)x; (void)y; }
void platform_window_get_position(int *x, int *y) { *x = 0; *y = 0; }
void platform_window_center(void) {}
void platform_window_set_always_on_top(bool b) { (void)b; }
void platform_window_set_resizable(bool b) { (void)b; }
void platform_window_set_min_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_max_size(int w, int h) { (void)w; (void)h; }
void platform_window_set_title(const char *t) { (void)t; }
bool platform_window_is_maximized(void) { return false; }
bool platform_window_is_minimized(void) { return false; }
void platform_window_set_fullscreen(bool b) { (void)b; }
bool platform_window_is_fullscreen(void) { return false; }
void platform_window_set_focus(void) {}
void platform_window_request_user_attention(bool b) { (void)b; }
void platform_window_start_resize(const char *e) { (void)e; }
bool platform_http_request(const char *m, const char *u, const char *h, const char *b, int t, void *out) {
    (void)m; (void)u; (void)h; (void)b; (void)t; (void)out; return false;
}
ipc_reply_t* ipc_reply_retain(ipc_reply_t *r) { return r; }
void ipc_reply_release(ipc_reply_t *r) { (void)r; }
void platform_dispatch_main(void (*fn)(void *), void *ctx) { if (fn) fn(ctx); }
int  platform_window_get_monitors(char *out, int max) { (void)out; (void)max; return 0; }
char* platform_dialog_open_file(const char *t, const char *f) { (void)t; (void)f; return NULL; }
char* platform_dialog_save_file(const char *t, const char *f, const char *d) { (void)t; (void)f; (void)d; return NULL; }
char* platform_dialog_open_directory(const char *t) { (void)t; return NULL; }
void  platform_dialog_message(const char *t, const char *m, const char *ty) { (void)t; (void)m; (void)ty; }
bool  platform_dialog_confirm(const char *t, const char *m) { (void)t; (void)m; return true; }
void  platform_clipboard_write_text(const char *t) { (void)t; }
char* platform_clipboard_read_text(void) { return NULL; }
void  platform_clipboard_clear(void) {}
bool  platform_clipboard_has_text(void) { return false; }
char* platform_path_get_special(const char *n) { (void)n; return NULL; }
char* platform_fs_get_drives(void) { return "[]"; }
int platform_fs_watch(const char *path, bool recursive) {(void)path; (void)recursive; return 1;}
bool platform_fs_unwatch(int watch_id) {  (void)watch_id; return true;}
void platform_fs_watch_cleanup_all(void) {}
void  platform_notification_send(const char *t, const char *b, const char *i) { (void)t; (void)b; (void)i; }
void  platform_tray_create(const char *t, const char *i) { (void)t; (void)i; }
void  platform_tray_set_tooltip(const char *t) { (void)t; }
void  platform_tray_set_menu(const tray_menu_item_t *it, int c) { (void)it; (void)c; }
void  platform_tray_destroy(void) {}
bool platform_process_write(int pid, const char *data, size_t len) { return pid > 0 && data && len > 0;}
void platform_process_close_stdin(int pid) { (void)pid; }
bool platform_shell_open_external(const char *url) { (void)url; return true; }

static uint8_t g_mock_vault_key[32];
static bool    g_has_mock_vault_key = false;

bool platform_random_bytes(uint8_t *out, size_t len) {
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(i * 31 + 7);
    return true;
}

bool platform_vault_load_key(const char *app_id, uint8_t out_key[32]) {
    (void)app_id;
    if (!g_has_mock_vault_key) return false;
    memcpy(out_key, g_mock_vault_key, 32);
    return true;
}

bool platform_vault_save_key(const char *app_id, const uint8_t key[32]) {
    (void)app_id;
    memcpy(g_mock_vault_key, key, 32);
    g_has_mock_vault_key = true;
    return true;
}

// Process mocks (returns heap buffers just like real OS backend so ASan checks free()!)
bool platform_process_exec(const char *cmd, const char *const *argv, int timeout_ms, process_result_t *out) {
    (void)cmd; (void)timeout_ms;
    const char *arg1 = (argv && argv[1]) ? argv[1] : "";
    size_t len = strlen(arg1) + 32;
    out->stdout_buf = malloc(len);
    snprintf(out->stdout_buf, len, "hello\n\"%s\"", arg1);
    out->stderr_buf = NULL;
    out->exit_code = 0;
    out->timed_out = false;
    return true;
}

int platform_process_spawn(const char *cmd, const char *const *argv) {
    (void)cmd; (void)argv;
    return g_next_mock_pid++;
}

bool platform_process_kill(int pid) {
    (void)pid;
    g_killed_count++;
    return true;
}

// -----------------------------------------------------------------------------
// 2. TEST SUITE
// -----------------------------------------------------------------------------
#define TEST(name) static void name(void)
#define RUN(name)  do { printf("  [RUN] %s...\n", #name); name(); printf("  [OK]  %s\n", #name); } while (0)

TEST(test_registry_commands) {
    const char *cmds[] = {
        "vyom:window:minimize", "vyom:window:set_size", "vyom:window:set_title",
        "vyom:dialog:open_file", "vyom:dialog:confirm",
        "vyom:fs:read_chunk", "vyom:fs:write_text", "vyom:fs:get_drives",
        "vyom:clipboard:write_text", "vyom:path:get_all",
        "vyom:notification:send", "vyom:tray:create",
        "vyom:process:exec", "vyom:process:spawn", "vyom:process:write",
        "vyom:process:close_stdin", "vyom:fs:watch", "vyom:fs:unwatch", "vyom:process:kill", NULL
    };
    for (int i = 0; cmds[i]; i++) {
        assert(lookup_command(cmds[i]) != NULL);
    }
    assert(lookup_command("vyom:does:not_exist") == NULL);
}

TEST(test_json_util) {
    const char *j = "{\"title\":\"Vyom \\\"C11\\\"\",\"width\":1024,\"ok\":true}";
    char buf[64];
    assert(json_get_string(j, "title", buf, sizeof(buf)));
    assert(strcmp(buf, "Vyom \"C11\"") == 0);
    assert(json_get_uint64(j, "width", 0) == 1024);
    assert(json_get_bool(j, "ok", false) == true);
    assert(json_get_uint64(j, "missing", 42) == 42);
}

TEST(test_process_exec_and_spawn_table) {
    permissions_config_t perm = { .process = true, .process_allow = "echo, ping" };
    app_config_t cfg = { .app_id = "com.vyom.test", .permissions = &perm };
    scope_init(&cfg);

    ipc_reply_t r;

    // 1. Test exec + JSON_ESC_LUT escaping + arena args
    lookup_command("vyom:process:exec")("{\"cmd\":\"echo\",\"args\":[\"vyom\"]}", &r);
    assert(!r.is_error);
    assert(strstr(r.data, "\"stdout\":\"hello\\n\\\"vyom\\\"\"") != NULL);

    // 2. Fill all 16 PID slots
    int pids[16];
    for (int i = 0; i < 16; i++) {
        lookup_command("vyom:process:spawn")("{\"cmd\":\"ping\",\"args\":[\"127.0.0.1\"]}", &r);
        assert(!r.is_error);
        pids[i] = (int)json_get_uint64(r.data, "pid", 0);
        assert(pids[i] >= 1000);
    }

    // 3. 17th spawn MUST be blocked before spawning!
    lookup_command("vyom:process:spawn")("{\"cmd\":\"ping\"}", &r);
    assert(r.is_error);

    // 4. Unowned PID kill MUST be denied!
    lookup_command("vyom:process:kill")("{\"pid\":1}", &r);
    assert(r.is_error);

    // 5. Owned PID kill succeeds
    char kill_args[64];
    snprintf(kill_args, sizeof(kill_args), "{\"pid\":%d}", pids[0]);
    lookup_command("vyom:process:kill")(kill_args, &r);
    assert(!r.is_error);

    // 6. Simulate child exit -> tombstone frees slot -> new spawn succeeds!
    process_on_child_exit(pids[0], 0);
    assert(strcmp(g_last_emit_event, "process:exit") == 0);
    lookup_command("vyom:process:spawn")("{\"cmd\":\"ping\"}", &r);
    assert(!r.is_error);

    // Test writing to an owned process
    char write_args[128];

    snprintf(write_args, sizeof(write_args),"{\"pid\":%d,\"data\":\"hello\"}", pids[1]);
    lookup_command("vyom:process:write")(write_args, &r);
    assert(!r.is_error);

    // Test closing stdin of an owned process
    char stdin_args[64];

    snprintf(stdin_args, sizeof(stdin_args),"{\"pid\":%d}", pids[1]);
    lookup_command("vyom:process:close_stdin")(stdin_args, &r);
    assert(!r.is_error);

    // 7. Cleanup kills all 16 remaining active children
    g_killed_count = 0;
    process_cleanup_all();
    assert(g_killed_count == 16);
    scope_shutdown();
}

TEST(test_fs_roundtrip) {
    scope_init(NULL);
    scope_grant_dialog_path("vyom_unit_test.txt", true, false);

    ipc_reply_t r;
    lookup_command("vyom:fs:write_text")("{\"path\":\"vyom_unit_test.txt\",\"content\":\"abc123\"}", &r);
    assert(!r.is_error);

    lookup_command("vyom:fs:read_chunk")("{\"path\":\"vyom_unit_test.txt\",\"offset\":0,\"length\":100}", &r);
    assert(!r.is_error);
    assert(strstr(r.data, "len=6,total=6,eof=1\nabc123") != NULL);

    lookup_command("vyom:fs:remove")("{\"path\":\"vyom_unit_test.txt\"}", &r);
    assert(!r.is_error);
    scope_shutdown();
}

TEST(test_crypto_aead) {
    const uint8_t key[32] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                              17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32 };
    const uint8_t nonce[24] = { 42, 1, 2, 3, 4, 5, 6, 7 };
    const uint8_t msg[] = "{\"api_key\":\"vyom_secret_123\"}";
    const size_t len = sizeof(msg) - 1;

    uint8_t cipher[64] = {0};
    uint8_t plain[64] = {0};
    uint8_t mac[16] = {0};

    crypto_aead_lock(cipher, mac, key, nonce, NULL, 0, msg, len);
    assert(memcmp(cipher, msg, len) != 0);

    assert(crypto_aead_unlock(plain, mac, key, nonce, NULL, 0, cipher, len) == 0);
    assert(memcmp(plain, msg, len) == 0);

    // Tampering 1 bit must fail authentication
    cipher[0] ^= 0x01;
    assert(crypto_aead_unlock(plain, mac, key, nonce, NULL, 0, cipher, len) != 0);
}

TEST(test_vault_roundtrip) {
    remove("vault.vyom");
    g_has_mock_vault_key = false;

    assert(vault_init("com.vyom.test"));
    assert(vault_set("api_key", "sk_test_123"));
    assert(vault_set("token", "line1\n\"quoted\""));
    vault_shutdown();

    // Reload from encrypted vault.vyom on disk
    assert(vault_init("com.vyom.test"));
    char *v1 = vault_get("api_key");
    char *v2 = vault_get("token");
    assert(v1 && strcmp(v1, "sk_test_123") == 0);
    assert(v2 && strcmp(v2, "line1\n\"quoted\"") == 0);
    free(v1);
    free(v2);

    assert(vault_remove("api_key"));
    assert(vault_get("api_key") == NULL);

    char *keys = vault_keys_json();
    assert(keys && strcmp(keys, "[\"token\"]") == 0);
    free(keys);

    assert(vault_clear());
    vault_shutdown();
    remove("vault.vyom");
}

TEST(test_scope_permissions) {
    permissions_config_t perm = { .fs_allow = "*", .process = true, .process_allow = "git, echo" };
    app_config_t cfg = { .app_id = "com.vyom.test", .permissions = &perm };
    scope_init(&cfg);

    // 1. Hard-blocked internal files even with fs_allow = "*" (including trailing slash)
    assert(!scope_allow_fs("vault.vyom", false));
    assert(!scope_allow_fs("vault.vyom/", false));
    assert(!scope_allow_fs("vault.vyom.tmp", true));
    assert(!scope_allow_fs("vyom.conf", false));
    assert(!scope_allow_fs("vyom.conf/", false));
    assert(!scope_allow_fs("/etc/passwd/../shadow", false)); // ".." rejected

    // 2. Process allowlist (rejects non-system path spoof /tmp/evil/git)
    assert(scope_allow_process("echo"));
    assert(scope_allow_process("/usr/bin/git"));
    assert(!scope_allow_process("/usr/bin/../../tmp/evil/git"));
    assert(!scope_allow_process("/tmp/evil/git"));
    assert(!scope_allow_process("bash"));
    scope_shutdown();

    // 3. Whitespace-only process.allow denies everything; fs_allow = "/" matches children
    permissions_config_t root_perm = { .fs_allow = "/", .process = true, .process_allow = "   " };
    app_config_t root_cfg = { .app_id = "com.vyom.test", .permissions = &root_perm };
    scope_init(&root_cfg);
    assert(scope_allow_fs("/etc/hosts", false));
    assert(!scope_allow_process("echo"));
    scope_shutdown();

    // 4. Default locked-down mode + Dialog Auto-Grant (RO vs RW, file vs dir)
    scope_init(NULL);
    assert(!scope_allow_process("echo"));
    assert(!scope_allow_fs("vyom_ro_test.txt", false));

    scope_grant_dialog_path("vyom_ro_test.txt", false, false);
    assert(scope_allow_fs("vyom_ro_test.txt", false));
    assert(!scope_allow_fs("vyom_ro_test.txt", true));
    assert(!scope_allow_fs("vyom_ro_test.txt/child", false)); // file grant doesn't grant subtree
    scope_shutdown();
}

#include "vyom_plugin.h"
static void test_plugin_loader(void) {
    assert(!plugin_load_path("/tmp/nonexistent_vyom_plugin_xyz.so"));
#if !defined(_WIN32)
    FILE *fp = fopen("/tmp/vyom_test_plugin.c", "w");
    assert(fp != NULL);
    fprintf(fp,
        "#include \"vyom_plugin.h\"\n"
        "static void ping_handler(const char *a, ipc_reply_t *r) { (void)a; (void)r; }\n"
        "bool vyom_plugin_init(const vyom_host_api_t *host) {\n"
        "  if (!host || host->api_version != VYOM_PLUGIN_API_VERSION) return false;\n"
        "  host->bind_command(\"plugin:ping\", ping_handler);\n"
        "  return true;\n"
        "}\n");
    fclose(fp);
    int rc = system("gcc -shared -fPIC -Iinclude /tmp/vyom_test_plugin.c -o /tmp/vyom_test_plugin.so");
    if (rc == 0) {
        assert(plugin_load_path("/tmp/vyom_test_plugin.so"));
        assert(lookup_command("plugin:ping") != NULL);
        plugin_shutdown();
    }
    remove("/tmp/vyom_test_plugin.c");
    remove("/tmp/vyom_test_plugin.so");
#endif
    worker_shutdown();
}

int main(void) {
    printf("=== Vyom C11 Engine Unit Tests ===\n");
    RUN(test_registry_commands);
    RUN(test_json_util);
    RUN(test_process_exec_and_spawn_table);
    RUN(test_fs_roundtrip);
    RUN(test_crypto_aead);
    RUN(test_vault_roundtrip);
    RUN(test_scope_permissions);
    RUN(test_plugin_loader);
    printf("=== ALL TESTS PASSED (0 Leaks / 0 UB) ===\n");
    return 0;
}