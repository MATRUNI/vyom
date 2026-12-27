#ifndef FS_H
#define FS_H
#include "platform.h"

void handle_fs_file_info(const char *args, ipc_reply_t *reply);

void handle_fs_read_chunk(const char *args, ipc_reply_t *reply);

void handle_fs_write_text(const char *args, ipc_reply_t *reply);

void handle_fs_read_dir(const char *args, ipc_reply_t *reply);

void handle_fs_create_file(const char *args, ipc_reply_t *reply);

void handle_fs_create_dir(const char *args, ipc_reply_t *reply);

void handle_fs_remove(const char *args, ipc_reply_t *reply);

void handle_fs_rename(const char *args, ipc_reply_t *reply);

void handle_fs_copy(const char *args, ipc_reply_t *reply);

void handle_fs_get_drives(const char *args, ipc_reply_t *reply);

void handle_fs_watch(const char *args, ipc_reply_t *reply);

void handle_fs_unwatch(const char *args, ipc_reply_t *reply);

void fs_on_watch_event(int watch_id, const char *path, const char *event);

#endif