#include "settings.h"
#include "lang.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "esp_log.h"
#include "nvs.h"

static const char* TAG = "settings";

#define SETTINGS_VERSION SETTINGS_VERSION_CURRENT /* v3 grid + bar slots, v4 custom text, v5 units, v6 all pages grids */
#define NVS_NAMESPACE "klmdash"
#define NVS_KEY "cfg"

/* v2 blob, kept only to convert it. */
typedef struct {
	uint8_t channel;
	float alarm_lo;
	float alarm_hi;
} v2_tile_t;

typedef struct {
	uint32_t version;
	v2_tile_t tiles[9];
	bool demo;
	uint8_t style;
} v2_settings_t;

/* v3 blob: same as v4 without the custom texts. */
typedef struct {
	uint8_t type, x, y, w, h, reserved;
	uint16_t id;
	float alarm_lo, alarm_hi;
} v3_item_t;

typedef struct {
	uint32_t version;
	struct {
		uint8_t count;
		v3_item_t items[LAYOUT_MAX];
	} layout;
	uint16_t bar[BAR_SLOTS];
	bool demo;
} v3_settings_t;

/* v5 blob: one layout (COURSE) instead of USER_PAGES, no page names. */
typedef struct {
	uint32_t version;
	layout_t layout;
	uint16_t bar[BAR_SLOTS];
	char bar_label[BAR_SLOTS][LAYOUT_LABEL_LEN];
	bool demo;
	uint8_t pressure_unit;
	uint8_t mixture_unit;
	float stoich;
	uint8_t spare[32];
} v5_settings_t;

/* v4 blob: v5 without units and spare bytes. */
typedef struct {
	uint32_t version;
	layout_t layout;
	uint16_t bar[BAR_SLOTS];
	char bar_label[BAR_SLOTS][LAYOUT_LABEL_LEN];
	bool demo;
} v4_settings_t;

static dash_settings_t s_live;

void settings_apply_units(const dash_settings_t* s) {
	lang_set(s->lang); /* before the channel view: it holds the translated names */
	channels_set_units(s->pressure_unit, s->mixture_unit, s->stoich);
	actions_set_mixture_scale(s->mixture_unit == MIXTURE_AFR ? s->stoich : 1.0f);
}

dash_settings_t* settings(void) {
	return &s_live;
}

layout_item_t settings_value_item(uint8_t ch, int x, int y, int w, int h) {
	const channel_t* c = channel_base(ch); /* defaults in stored units */
	layout_item_t it = { 0 };
	it.type = ITEM_VALUE;
	it.x = (uint8_t)x;
	it.y = (uint8_t)y;
	it.w = (uint8_t)w;
	it.h = (uint8_t)h;
	it.id = ch;
	it.alarm_lo = c->alarm_lo;
	it.alarm_hi = c->alarm_hi;
	return it;
}

static void layout_from_channels(layout_t* l, const uint8_t ch[9], const float* lo, const float* hi) {
	memset(l, 0, sizeof(*l));
	/* rev counter + gear on top, 3 x 3 value tiles below */
	l->items[l->count++] = (layout_item_t){ .type = ITEM_RPM, .x = 0, .y = 0, .w = 5, .h = 1 };
	l->items[l->count++] = (layout_item_t){ .type = ITEM_GEAR, .x = 5, .y = 0, .w = 1, .h = 1 };
	for (int i = 0; i < 9; i++) {
		layout_item_t it = settings_value_item(ch[i], (i % 3) * 2, 1 + i / 3, 2, 1);
		if (lo && hi) {
			it.alarm_lo = lo[i];
			it.alarm_hi = hi[i];
		}
		l->items[l->count++] = it;
	}
}

static layout_item_t status_item(uint16_t ind, int x, int y, int w, int h) {
	return (layout_item_t){ .type = ITEM_STATUS, .x = (uint8_t)x, .y = (uint8_t)y, .w = (uint8_t)w, .h = (uint8_t)h,
		.id = ind, .alarm_lo = NAN, .alarm_hi = NAN };
}

static layout_item_t button_item(uint16_t action, int x, int y, int w, int h) {
	return (layout_item_t){ .type = ITEM_BUTTON, .x = (uint8_t)x, .y = (uint8_t)y, .w = (uint8_t)w, .h = (uint8_t)h,
		.id = action, .alarm_lo = NAN, .alarm_hi = NAN };
}

/* Values in 2 x 1 tiles, three per row, from row y0. */
static void add_values(layout_t* l, const uint8_t* ch, int n, int y0) {
	for (int i = 0; i < n && l->count < LAYOUT_MAX; i++) {
		l->items[l->count++] = settings_value_item(ch[i], (i % 3) * 2, y0 + i / 3, 2, 1);
	}
}

static const char* DEFAULT_PAGE_NAMES[USER_PAGES] = { "COURSE", "MODES", "TEMP", "EGT", "CRUISE" };

const char* settings_default_page_name(int page) {
	return page >= 0 && page < USER_PAGES ? DEFAULT_PAGE_NAMES[page] : "";
}

void settings_default_page(dash_settings_t* s, int page) {
	if (page < 0 || page >= USER_PAGES) {
		return;
	}
	layout_t* l = &s->pages[page];
	memset(l, 0, sizeof(*l));
	snprintf(s->page_name[page], PAGE_NAME_LEN, "%s", DEFAULT_PAGE_NAMES[page]);
	switch (page) {
	case 0: {
		static const uint8_t ch[9] = {
			CH_LAMBDA1, CH_OIL_PRESS, CH_T_CLT,
			CH_LAMBDA2, CH_MAP, CH_T_OIL,
			CH_TIMING, CH_VBATT, CH_EGT_MAX,
		};
		layout_from_channels(l, ch, NULL, NULL);
		break;
	}
	case 1: {
		/* the old MODES page: ALS / launch / TC indicators, then their values */
		for (int i = 0; i < 10; i++) {
			l->items[l->count++] = status_item((uint16_t)(IND_ALS_TUNE + i), i % 6, i / 6, 1, 1);
		}
		static const uint8_t ch[5] = { CH_ALS_TIME, CH_ALS_CUT, CH_ALS_TIMING, CH_BOOST_TARGET, CH_TC_TRIM };
		add_values(l, ch, 5, 2);
		break;
	}
	case 2: {
		static const uint8_t ch[10] = {
			CH_T_CLT, CH_T_IAT, CH_T_OIL, CH_T_FUEL, CH_T_AMBIENT,
			CH_T_AUX1, CH_T_AUX2, CH_T_COMPRESSOR, CH_T_TRANS, CH_T_MCU,
		};
		add_values(l, ch, 10, 0);
		break;
	}
	case 3: {
		static const uint8_t ch[9] = { CH_EGT1, CH_EGT2, CH_EGT3, CH_EGT4, CH_EGT5, CH_EGT6, CH_EGT7, CH_EGT8, CH_EGT_MAX };
		add_values(l, ch, 9, 0);
		break;
	}
	default: {
		/* the old CRUISE page: state, set speed, speed, then the cruise and pit buttons */
		l->items[l->count++] = status_item(IND_CRUISE, 0, 0, 2, 1);
		l->items[l->count++] = settings_value_item(CH_CRUISE_TARGET, 2, 0, 2, 1);
		l->items[l->count++] = settings_value_item(CH_SPEED, 4, 0, 2, 1);
		static const uint16_t act[8] = { 13, 14, 15, 16, 17, 18, 6, 7 }; /* ON SET RES + - OFF, PIT 2, PIT 3 */
		for (int i = 0; i < 6; i++) {
			l->items[l->count++] = button_item(act[i], (i % 3) * 2, 1 + i / 3, 2, 1);
		}
		l->items[l->count++] = button_item(act[6], 0, 3, 3, 1);
		l->items[l->count++] = button_item(act[7], 3, 3, 3, 1);
		break;
	}
	}
}

void settings_preset_gauges(dash_settings_t* s, int page) {
	if (page < 0 || page >= USER_PAGES) {
		return;
	}
	layout_t* l = &s->pages[page];
	memset(l, 0, sizeof(*l));
	/* round rev counter in the middle, two round gauges and two tiles on each side */
	l->items[l->count++] = (layout_item_t){ .type = ITEM_TACH, .x = 2, .y = 0, .w = 2, .h = 4, .alarm_lo = NAN, .alarm_hi = NAN };
	static const uint8_t dials[4] = { CH_VBATT, CH_FUEL_PRESS, CH_OIL_PRESS, CH_MAP };
	static const uint8_t dial_x[4] = { 0, 1, 4, 5 };
	for (int i = 0; i < 4; i++) {
		layout_item_t it = settings_value_item(dials[i], dial_x[i], 0, 1, 2);
		it.type = ITEM_DIAL;
		l->items[l->count++] = it;
	}
	static const uint8_t ch[8] = {
		CH_T_IAT, CH_ETHANOL, CH_LAMBDA1, CH_LAMBDA_TARGET,
		CH_EGT_MAX, CH_T_FUEL, CH_TIMING, CH_T_CLT,
	};
	static const uint8_t tile_x[4] = { 0, 1, 4, 5 };
	for (int i = 0; i < 8; i++) {
		l->items[l->count++] = settings_value_item(ch[i], tile_x[i % 4], 2 + i / 4, 1, 1);
	}
}

void settings_default_bar(dash_settings_t* s) {
	/* the v2 bar: LAUNCH, ALS, TC, TC preset, MAP 2, PIT */
	static const uint16_t bar[BAR_SLOTS] = { 1, 2, 3, 8, 4, 5 };
	memcpy(s->bar, bar, sizeof(bar));
}

void settings_defaults(dash_settings_t* s) {
	memset(s, 0, sizeof(*s));
	s->version = SETTINGS_VERSION;
	for (int p = 0; p < USER_PAGES; p++) {
		settings_default_page(s, p);
	}
	settings_default_bar(s);
	s->demo = false;
	s->pressure_unit = PRESSURE_BAR;
	s->mixture_unit = MIXTURE_LAMBDA;
	s->stoich = 14.7f;
}

static bool convert_v4(const v4_settings_t* old, dash_settings_t* s) {
	if (old->version != 4) {
		return false;
	}
	settings_defaults(s);
	s->pages[0] = old->layout;
	memcpy(s->bar, old->bar, sizeof(s->bar));
	memcpy(s->bar_label, old->bar_label, sizeof(s->bar_label));
	s->demo = old->demo;
	return true;
}

static bool convert_v5(const v5_settings_t* old, dash_settings_t* s) {
	if (old->version != 5) {
		return false;
	}
	settings_defaults(s); /* pages 1..4 get the default grids that copy the old fixed pages */
	s->pages[0] = old->layout;
	memcpy(s->bar, old->bar, sizeof(s->bar));
	memcpy(s->bar_label, old->bar_label, sizeof(s->bar_label));
	s->demo = old->demo;
	s->pressure_unit = old->pressure_unit;
	s->mixture_unit = old->mixture_unit;
	s->stoich = old->stoich;
	return true;
}

static bool convert_v2(const v2_settings_t* old, dash_settings_t* s) {
	if (old->version != 2) {
		return false;
	}
	settings_defaults(s);
	/* v2 tiles had no custom text */
	uint8_t ch[9];
	float lo[9], hi[9];
	for (int i = 0; i < 9; i++) {
		ch[i] = old->tiles[i].channel < CH_COUNT ? old->tiles[i].channel : CH_RPM;
		lo[i] = old->tiles[i].alarm_lo;
		hi[i] = old->tiles[i].alarm_hi;
	}
	layout_from_channels(&s->pages[0], ch, lo, hi);
	s->demo = old->demo;
	return true;
}

static bool convert_v3(const v3_settings_t* old, dash_settings_t* s) {
	if (old->version != 3) {
		return false;
	}
	settings_defaults(s);
	s->pages[0].count = old->layout.count > LAYOUT_MAX ? LAYOUT_MAX : old->layout.count;
	for (int i = 0; i < s->pages[0].count; i++) {
		const v3_item_t* o = &old->layout.items[i];
		layout_item_t* it = &s->pages[0].items[i];
		memset(it, 0, sizeof(*it));
		it->type = o->type;
		it->x = o->x;
		it->y = o->y;
		it->w = o->w;
		it->h = o->h;
		it->id = o->id;
		it->alarm_lo = o->alarm_lo;
		it->alarm_hi = o->alarm_hi;
	}
	memcpy(s->bar, old->bar, sizeof(s->bar));
	s->demo = old->demo;
	return true;
}

const char* settings_style_name(int style) {
	static const char* const NAMES[STYLE_LAST + 1] = { "Relief", "Plat", "Sombre", "Classique", "Nuit", "Bleu", "Jaune", "Cup", "Racing" };
	return style >= 0 && style <= STYLE_LAST ? NAMES[style] : NULL;
}

void settings_validate(dash_settings_t* s) {
	if (s->pressure_unit >= PRESSURE_UNIT_COUNT) {
		s->pressure_unit = PRESSURE_BAR;
	}
	if (s->mixture_unit >= MIXTURE_UNIT_COUNT) {
		s->mixture_unit = MIXTURE_LAMBDA;
	}
	if (!(s->stoich >= 5.0f && s->stoich <= 20.0f)) {
		s->stoich = 14.7f;
	}
	for (int p = 0; p < USER_PAGES; p++) {
		for (int i = 0; i < s->pages[p].count && i < LAYOUT_MAX; i++) {
			s->pages[p].items[i].label[LAYOUT_LABEL_LEN - 1] = 0;
		}
		s->page_name[p][PAGE_NAME_LEN - 1] = 0;
		if (!s->page_name[p][0]) {
			snprintf(s->page_name[p], PAGE_NAME_LEN, "%s", DEFAULT_PAGE_NAMES[p]);
		}
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		s->bar_label[i][LAYOUT_LABEL_LEN - 1] = 0;
	}
	for (int p = 0; p < USER_PAGES; p++) {
		layout_sanitize(&s->pages[p]);
		for (int i = 0; i < s->pages[p].count; i++) {
			layout_item_t* it = &s->pages[p].items[i];
			if ((it->type == ITEM_VALUE || it->type == ITEM_DIAL) && it->id >= CH_COUNT) {
				it->id = CH_RPM;
			}
			if (it->type == ITEM_BUTTON && !action_get(it->id)) {
				it->id = ACTION_NONE;
			}
			if (it->type == ITEM_STATUS && !indicator_get(it->id)) {
				it->id = 1;
			}
			if (it->type == ITEM_TACH) {
				it->led = it->led == TACH_NO_LEDS ? TACH_NO_LEDS : 0;
			} else if (it->type != ITEM_VALUE || !indicator_get(it->led)) {
				it->led = 0;
			}
		}
	}
	if (s->flat_style > STYLE_LAST) {
		s->flat_style = 0;
	}
	if (s->lang >= LANG_COUNT) {
		s->lang = LANG_FR;
	}
	if (s->ecu_proto > ECU_PROTO_SPEEDUINO) {
		s->ecu_proto = ECU_PROTO_KLM;
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		if (!action_get(s->bar[i])) {
			s->bar[i] = ACTION_NONE;
		}
	}
}

void settings_load(dash_settings_t* s) {
	nvs_handle_t h;
	bool ok = false;
	if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
		size_t len = 0;
		if (nvs_get_blob(h, NVS_KEY, NULL, &len) == ESP_OK) {
			if (len == sizeof(*s)) {
				ok = nvs_get_blob(h, NVS_KEY, s, &len) == ESP_OK && s->version == SETTINGS_VERSION;
			} else if (len == sizeof(v5_settings_t)) {
				v5_settings_t* old = malloc(sizeof(*old));
				ok = old && nvs_get_blob(h, NVS_KEY, old, &len) == ESP_OK && convert_v5(old, s);
				free(old);
				if (ok) {
					ESP_LOGI(TAG, "settings v5 converted to v6");
				}
			} else if (len == sizeof(v4_settings_t)) {
				v4_settings_t old;
				ok = nvs_get_blob(h, NVS_KEY, &old, &len) == ESP_OK && convert_v4(&old, s);
				if (ok) {
					ESP_LOGI(TAG, "settings v4 converted to v5");
				}
			} else if (len == sizeof(v3_settings_t)) {
				v3_settings_t old;
				ok = nvs_get_blob(h, NVS_KEY, &old, &len) == ESP_OK && convert_v3(&old, s);
				if (ok) {
					ESP_LOGI(TAG, "settings v3 converted to v4");
				}
			} else if (len == sizeof(v2_settings_t)) {
				v2_settings_t old;
				ok = nvs_get_blob(h, NVS_KEY, &old, &len) == ESP_OK && convert_v2(&old, s);
				if (ok) {
					ESP_LOGI(TAG, "settings v2 converted to v3");
				}
			}
		}
		nvs_close(h);
	}
	if (!ok) {
		ESP_LOGI(TAG, "no stored settings, using defaults");
		settings_defaults(s);
	}
	settings_validate(s);
	settings_apply_units(s);
}

void settings_save(const dash_settings_t* s) {
	nvs_handle_t h;
	if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
		ESP_LOGE(TAG, "nvs_open failed");
		return;
	}
	if (nvs_set_blob(h, NVS_KEY, s, sizeof(*s)) != ESP_OK || nvs_commit(h) != ESP_OK) {
		ESP_LOGE(TAG, "save failed");
	}
	nvs_close(h);
}
