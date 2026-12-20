#ifndef VYOM_SCOPE_H
#define VYOM_SCOPE_H

#include "app.h"
#include <stdbool.h>

void scope_init(const app_config_t *config);
void scope_shutdown(void);

bool scope_allow_fs(const char *path, bool write);
void scope_grant_dialog_path(const char *path, bool allow_write, bool is_dir);
bool scope_allow_process(const char *cmd);

#endif