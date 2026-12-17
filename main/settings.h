/*
 * Dash settings persisted in NVS (namespace "klmdash", blob "cfg").
 * v3 (2026-12-03): COURSE page as a free grid layout + configurable bottom bar.
 * v4 (2026-12-03): custom text on tiles and buttons.
 * v5 (2026-12-04): display units (pressure kPa / bar / psi, lambda or AFR) + spare bytes.
 * v6 (2026-12-04): every page (not only COURSE) is a grid, pages renamable.
 * v2 (3x3 tiles), v3, v4 and v5 blobs are converted on load.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "layout.h"

#define BAR_SLOTS 6
#define USER_PAGES 5
/* Which ECU feeds the dash (settings.ecu_proto) */
#define ECU_PROTO_KLM 0       /* epicEFI, KLM Dash protocol: values, states, buttons and commands */
#define ECU_PROTO_SPEEDUINO 1 /* Speeduino "Haltech" CAN broadcast: values only, nothing sent */        /* grid pages; DIAG stays fixed after them */
/* settings.flat_style */
#define STYLE_RELIEF 0
#define STYLE_FLAT 1
#define STYLE_DARK 2 /* grey tiles without colours, Share Tech digits (look of the epicEFI dash) */
#define STYLE_CLASSIC 3 /* analog look: black dials, white numbers, silver bezels, full needles; tiles as dark */
/* more analog themes: the classic dials with another palette (ui.c THEMES) */
#define STYLE_NIGHT 4   /* black faces, glowing orange ticks and numbers (night-lit cluster) */
#define STYLE_BLUE 5    /* deep blue faces, white ticks, red needle (race display) */
#define STYLE_YELLOW 6  /* yellow scale ring with black ticks, black centre, solid red zone */
#define STYLE_CUP 7     /* satin light disc with big black numbers, white ticks outside it, carbon centre, red LCD values */
#define STYLE_CLASSIC_LAST STYLE_CUP /* last analog theme (ui.c THEMES) */
#define STYLE_RACE 8    /* digital race display: rising segment rev bar, big gear, value boxes with scale and fill */
#define STYLE_LAST STYLE_RACE
/* the style's name as shown on the dash and sent to KLM Studio (French, translate with T()), NULL past STYLE_LAST */
const char* settings_style_name(int style);
#define PAGE_NAME_LEN 10    /* 9 characters + NUL */
#define SETTINGS_VERSION_CURRENT 6 /* blob version, also sent to KLM Studio (pc_link_server.c) */

typedef struct {
	uint32_t version;
	layout_t pages[USER_PAGES];                 /* one grid per page */
	char page_name[USER_PAGES][PAGE_NAME_LEN];  /* tab text */
	uint16_t bar[BAR_SLOTS];  /* bottom bar, action ids (actions.h), 0 = empty */
	char bar_label[BAR_SLOTS][LAYOUT_LABEL_LEN]; /* custom text, "" = action name */
	bool demo;
	uint8_t pressure_unit;    /* pressure_unit_t (channels.h) */
	uint8_t mixture_unit;     /* mixture_unit_t */
	float stoich;             /* AFR at lambda 1 when mixture_unit = AFR */
	uint8_t flat_style;       /* STYLE_*: 0 = relief (gloss, default), 1 = flat, 2 = dark; was spare: old blobs read 0 */
	uint8_t ecu_proto;        /* ECU_PROTO_*: 0 = epicEFI KLM protocol (default), 1 = Speeduino CAN; was spare */
	uint8_t lang;             /* LANG_* (lang.h): 0 = French (default), 1 = English; was spare */
	uint8_t spare[29];        /* zero; room for later options without a new blob version */
} dash_settings_t;

/* Pushes the unit choices to channels.c (call after load or after changing them). */
void settings_apply_units(const dash_settings_t* s);

/* Loads from flash, converting an older blob, or fills defaults. */
void settings_load(dash_settings_t* s);
void settings_defaults(dash_settings_t* s);
/* Default grid and name for one page, keeping everything else. */
void settings_default_page(dash_settings_t* s, int page);
const char* settings_default_page_name(int page);
void settings_default_bar(dash_settings_t* s);
/* Round gauges model on one page: rev counter dial, 4 round gauges, 8 tiles (name kept). */
void settings_preset_gauges(dash_settings_t* s, int page);
void settings_save(const dash_settings_t* s);
/* Clamps every field to a value this firmware can show (done on load, and on settings received from a PC). */
void settings_validate(dash_settings_t* s);

/* The live copy used by the UI. */
dash_settings_t* settings(void);

/* A value item for channel `ch` with that channel's default alarms. */
layout_item_t settings_value_item(uint8_t ch, int x, int y, int w, int h);
