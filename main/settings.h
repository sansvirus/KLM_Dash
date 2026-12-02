/*
 * Dash settings persisted in NVS (namespace "klmdash", blob "cfg").
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SETTINGS_TILE_COUNT 9

typedef struct {
	uint8_t channel;  /* channels.h id */
	float alarm_lo;   /* NAN = off */
	float alarm_hi;   /* NAN = off */
} tile_cfg_t;

typedef struct {
	uint32_t version;
	tile_cfg_t tiles[SETTINGS_TILE_COUNT];
	bool demo;
	uint8_t style; /* unused since the gauge style was dropped (2026-12-02); kept for the NVS blob layout */
} dash_settings_t;

enum { DASH_STYLE_TILES = 0, DASH_STYLE_GAUGES = 1 };

/* Loads from flash, or fills defaults when nothing valid is stored. */
void settings_load(dash_settings_t* s);
void settings_defaults(dash_settings_t* s);
void settings_save(const dash_settings_t* s);

/* The live copy used by the UI. */
dash_settings_t* settings(void);
