/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef PREFS_H
#define PREFS_H

#include <stdbool.h>
#include "core/llm_client.h"

bool prefs_load(llm_config_t *cfg);
bool prefs_save(const llm_config_t *cfg);

#endif /* PREFS_H */
