#include "settings.h"

#include <math.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "esp_log.h"
#include "nvs.h"

static const char* TAG = "settings";

#define SETTINGS_VERSION 5 /* v3: grid layout + bar slots, v4: custom text, v5: units */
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
	/* same picture as v2: rev counter + gear on top, 3 x 3 value tiles below */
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

void settings_default_layout(dash_settings_t* s) {
	static const uint8_t defaults[9] = {
		CH_LAMBDA1, CH_OIL_PRESS, CH_T_CLT,
		CH_LAMBDA2, CH_MAP, CH_T_OIL,
		CH_TIMING, CH_VBATT, CH_EGT_MAX,
	};
	layout_from_channels(&s->layout, defaults, NULL, NULL);
}

void settings_default_bar(dash_settings_t* s) {
	/* the v2 bar: LAUNCH, ALS, TC, TC preset, MAP 2, PIT */
	static const uint16_t bar[BAR_SLOTS] = { 1, 2, 3, 8, 4, 5 };
	memcpy(s->bar, bar, sizeof(bar));
}

void settings_defaults(dash_settings_t* s) {
	memset(s, 0, sizeof(*s));
	s->version = SETTINGS_VERSION;
	settings_default_layout(s);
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
	s->layout = old->layout;
	memcpy(s->bar, old->bar, sizeof(s->bar));
	memcpy(s->bar_label, old->bar_label, sizeof(s->bar_label));
	s->demo = old->demo;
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
	layout_from_channels(&s->layout, ch, lo, hi);
	s->demo = old->demo;
	return true;
}

static bool convert_v3(const v3_settings_t* old, dash_settings_t* s) {
	if (old->version != 3) {
		return false;
	}
	settings_defaults(s);
	s->layout.count = old->layout.count > LAYOUT_MAX ? LAYOUT_MAX : old->layout.count;
	for (int i = 0; i < s->layout.count; i++) {
		const v3_item_t* o = &old->layout.items[i];
		layout_item_t* it = &s->layout.items[i];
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

static void validate(dash_settings_t* s) {
	if (s->pressure_unit >= PRESSURE_UNIT_COUNT) {
		s->pressure_unit = PRESSURE_BAR;
	}
	if (s->mixture_unit >= MIXTURE_UNIT_COUNT) {
		s->mixture_unit = MIXTURE_LAMBDA;
	}
	if (!(s->stoich >= 5.0f && s->stoich <= 20.0f)) {
		s->stoich = 14.7f;
	}
	for (int i = 0; i < s->layout.count && i < LAYOUT_MAX; i++) {
		s->layout.items[i].label[LAYOUT_LABEL_LEN - 1] = 0;
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		s->bar_label[i][LAYOUT_LABEL_LEN - 1] = 0;
	}
	layout_sanitize(&s->layout);
	for (int i = 0; i < s->layout.count; i++) {
		layout_item_t* it = &s->layout.items[i];
		if (it->type == ITEM_VALUE && it->id >= CH_COUNT) {
			it->id = CH_RPM;
		}
		if (it->type == ITEM_BUTTON && !action_get(it->id)) {
			it->id = ACTION_NONE;
		}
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
	validate(s);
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
