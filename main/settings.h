/*
 * Dash settings persisted in NVS (namespace "klmdash", blob "cfg").
 * v3 (2026-12-03): COURSE page as a free grid layout + configurable bottom bar.
 * A v2 blob (3x3 tiles) is converted on load.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "layout.h"

#define BAR_SLOTS 6

typedef struct {
	uint32_t version;
	layout_t layout;          /* COURSE page */
	uint16_t bar[BAR_SLOTS];  /* bottom bar, action ids (actions.h), 0 = empty */
	bool demo;
} dash_settings_t;

/* Loads from flash, converting an older blob, or fills defaults. */
void settings_load(dash_settings_t* s);
void settings_defaults(dash_settings_t* s);
/* Defaults for the COURSE page only, keeping the bar and demo flag. */
void settings_default_layout(dash_settings_t* s);
void settings_default_bar(dash_settings_t* s);
void settings_save(const dash_settings_t* s);

/* The live copy used by the UI. */
dash_settings_t* settings(void);

/* A value item for channel `ch` with that channel's default alarms. */
layout_item_t settings_value_item(uint8_t ch, int x, int y, int w, int h);
