/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include <stdbool.h>
#include "core/llm_client.h"
#include "net/net.h"

/*
 * Opens the modal Settings dialog.
 * Returns true if the user clicked OK (and cfg was updated).
 */
bool ui_settings_show(llm_config_t *cfg, net_idle_fn idle_cb, void *idle_ctx);

#endif /* UI_SETTINGS_H */
