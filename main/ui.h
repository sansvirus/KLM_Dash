#pragma once

/* Builds every screen. Call with the LVGL port lock held. */
void ui_create(void);

#include <stdbool.h>

#include "settings.h"

/* KLM Studio (pc_link.c): replaces the live settings and redraws everything. Call with the LVGL
 * port lock held. Returns false, changing nothing, while the touch editor is open. */
bool ui_replace_settings(const dash_settings_t* s);
