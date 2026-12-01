#include "settings.h"

#include <string.h>

#include "channels.h"
#include "esp_log.h"
#include "nvs.h"

static const char* TAG = "settings";

#define SETTINGS_VERSION 2 /* v2 added style */
#define NVS_NAMESPACE "klmdash"
#define NVS_KEY "cfg"

static dash_settings_t s_live;

dash_settings_t* settings(void) {
	return &s_live;
}

static void set_tile(dash_settings_t* s, int i, uint8_t ch) {
	const channel_t* c = channel_get(ch);
	s->tiles[i].channel = ch;
	s->tiles[i].alarm_lo = c->alarm_lo;
	s->tiles[i].alarm_hi = c->alarm_hi;
}

void settings_defaults(dash_settings_t* s) {
	memset(s, 0, sizeof(*s));
	s->version = SETTINGS_VERSION;
	static const uint8_t defaults[SETTINGS_TILE_COUNT] = {
		CH_LAMBDA1, CH_OIL_PRESS, CH_T_CLT,
		CH_LAMBDA2, CH_MAP, CH_T_OIL,
		CH_TIMING, CH_VBATT, CH_EGT_MAX,
	};
	for (int i = 0; i < SETTINGS_TILE_COUNT; i++) {
		set_tile(s, i, defaults[i]);
	}
	s->demo = false;
	s->style = DASH_STYLE_TILES;
}

void settings_load(dash_settings_t* s) {
	nvs_handle_t h;
	size_t len = sizeof(*s);
	bool ok = false;
	if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
		ok = nvs_get_blob(h, NVS_KEY, s, &len) == ESP_OK && len == sizeof(*s) && s->version == SETTINGS_VERSION;
		nvs_close(h);
	}
	if (!ok) {
		ESP_LOGI(TAG, "no stored settings, using defaults");
		settings_defaults(s);
		return;
	}
	if (s->style > DASH_STYLE_GAUGES) {
		s->style = DASH_STYLE_TILES;
	}
	for (int i = 0; i < SETTINGS_TILE_COUNT; i++) {
		if (s->tiles[i].channel >= CH_COUNT) {
			set_tile(s, i, CH_RPM);
		}
	}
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
