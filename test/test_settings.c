/* Host tests: settings v6 (every page a grid, page names) and the v5 -> v6 conversion. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "actions.h"
#include "channels.h"
#include "settings.h"
#include "lang.h"

unsigned char g_nvs_blob[65536];
size_t g_nvs_len;

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* Same layout as settings.c's v5_settings_t (the shipped 2026-12-04 blob). */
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
} v5_blob_t;

/* Every item inside the grid, no two overlapping. */
static int grid_ok(const layout_t* l) {
	unsigned char cell[GRID_ROWS][GRID_COLS] = { 0 };
	for (int i = 0; i < l->count; i++) {
		const layout_item_t* it = &l->items[i];
		if (it->x + it->w > GRID_COLS || it->y + it->h > GRID_ROWS || !it->w || !it->h) return 0;
		for (int y = it->y; y < it->y + it->h; y++)
			for (int x = it->x; x < it->x + it->w; x++)
				if (cell[y][x]++) return 0;
	}
	return 1;
}

static int count_type(const layout_t* l, int type) {
	int n = 0;
	for (int i = 0; i < l->count; i++) n += l->items[i].type == type;
	return n;
}

static void test_defaults(void) {
	static dash_settings_t s;
	settings_defaults(&s);
	static const char* names[USER_PAGES] = { "COURSE", "MODES", "TEMP", "EGT", "CRUISE" };
	for (int p = 0; p < USER_PAGES; p++) {
		CHECK(strcmp(s.page_name[p], names[p]) == 0);
		CHECK(s.pages[p].count > 0 && s.pages[p].count <= LAYOUT_MAX);
		CHECK(grid_ok(&s.pages[p]));
		layout_t copy = s.pages[p];
		layout_sanitize(&copy);
		CHECK(copy.count == s.pages[p].count); /* sanitize keeps every default item */
		for (int i = 0; i < s.pages[p].count; i++) {
			const layout_item_t* it = &s.pages[p].items[i];
			if (it->type == ITEM_VALUE) CHECK(it->id < CH_COUNT);
			if (it->type == ITEM_BUTTON) CHECK(action_get(it->id) != NULL);
			if (it->type == ITEM_STATUS) CHECK(indicator_get(it->id) != NULL);
		}
	}
	CHECK(count_type(&s.pages[0], ITEM_RPM) == 1 && count_type(&s.pages[0], ITEM_GEAR) == 1);
	CHECK(count_type(&s.pages[1], ITEM_STATUS) == 10 && count_type(&s.pages[1], ITEM_VALUE) == 5);
	CHECK(count_type(&s.pages[2], ITEM_VALUE) == 10);
	CHECK(count_type(&s.pages[3], ITEM_VALUE) == 9);
	CHECK(count_type(&s.pages[4], ITEM_STATUS) == 1 && count_type(&s.pages[4], ITEM_BUTTON) == 8);
	CHECK(s.pages[4].items[0].id == IND_CRUISE);
	for (int p = 0; p < USER_PAGES; p++) CHECK(strcmp(settings_default_page_name(p), names[p]) == 0);
	CHECK(strcmp(settings_default_page_name(USER_PAGES), "") == 0);
}

static void test_v5_conversion(void) {
	static v5_blob_t old;
	memset(&old, 0, sizeof(old));
	old.version = 5;
	old.layout.count = 2;
	old.layout.items[0] = (layout_item_t){ .type = ITEM_VALUE, .x = 0, .y = 0, .w = 3, .h = 2, .id = CH_MAP, .alarm_lo = NAN, .alarm_hi = 250 };
	snprintf(old.layout.items[0].label, LAYOUT_LABEL_LEN, "Boost");
	old.layout.items[1] = (layout_item_t){ .type = ITEM_BUTTON, .x = 3, .y = 0, .w = 3, .h = 1, .id = 2, .alarm_lo = NAN, .alarm_hi = NAN };
	old.bar[0] = 3;
	snprintf(old.bar_label[0], LAYOUT_LABEL_LEN, "Antipat");
	old.demo = true;
	old.pressure_unit = 2;
	old.mixture_unit = 1;
	old.stoich = 9.8f;
	CHECK(sizeof(v5_blob_t) != sizeof(dash_settings_t));
	memcpy(g_nvs_blob, &old, sizeof(old));
	g_nvs_len = sizeof(old);

	static dash_settings_t s;
	settings_load(&s);
	CHECK(s.version == 6);
	CHECK(s.pages[0].count == 2);
	CHECK(s.pages[0].items[0].id == CH_MAP && s.pages[0].items[0].w == 3 && s.pages[0].items[0].alarm_hi == 250);
	CHECK(strcmp(s.pages[0].items[0].label, "Boost") == 0);
	CHECK(s.pages[0].items[1].type == ITEM_BUTTON && s.pages[0].items[1].id == 2);
	CHECK(s.bar[0] == 3 && strcmp(s.bar_label[0], "Antipat") == 0);
	CHECK(s.demo && s.pressure_unit == 2 && s.mixture_unit == 1 && fabsf(s.stoich - 9.8f) < 1e-6f);
	CHECK(strcmp(s.page_name[0], "COURSE") == 0 && strcmp(s.page_name[4], "CRUISE") == 0);
	CHECK(count_type(&s.pages[2], ITEM_VALUE) == 10); /* other pages: defaults copying the old fixed pages */

	/* round trip v6 with renamed pages and an unknown indicator */
	snprintf(s.page_name[1], PAGE_NAME_LEN, "ALS/TC");
	s.page_name[3][0] = 0; /* empty name -> default */
	s.pages[1].items[0].id = 999;
	settings_save(&s);
	CHECK(g_nvs_len == sizeof(dash_settings_t));
	static dash_settings_t r;
	settings_load(&r);
	CHECK(strcmp(r.page_name[1], "ALS/TC") == 0);
	CHECK(strcmp(r.page_name[3], "EGT") == 0);
	CHECK(r.pages[1].items[0].id == IND_ALS_TUNE);
	/* corner dot: kept on a value tile, dropped when unknown or on another item type */
	r.pages[2].items[0].led = IND_FAN1;   /* TEMP: value tile */
	r.pages[2].items[1].led = 200;        /* unknown indicator */
	r.pages[4].items[0].led = IND_FAN1;   /* CRUISE: status tile */
	settings_save(&r);
	static dash_settings_t q;
	settings_load(&q);
	CHECK(q.pages[2].items[0].led == IND_FAN1);
	CHECK(q.pages[2].items[1].led == 0);
	CHECK(q.pages[4].items[0].led == 0);
	/* ECU protocol: kept, unknown value back to epicEFI */
	CHECK(q.ecu_proto == ECU_PROTO_KLM); /* zero in every older blob */
	q.ecu_proto = ECU_PROTO_SPEEDUINO;
	settings_save(&q);
	settings_load(&r);
	CHECK(r.ecu_proto == ECU_PROTO_SPEEDUINO);
	r.ecu_proto = 7;
	settings_save(&r);
	settings_load(&q);
	CHECK(q.ecu_proto == ECU_PROTO_KLM);
	/* an unterminated name is cut */
	memset(r.page_name[2], 'X', PAGE_NAME_LEN);
	settings_save(&r);
	static dash_settings_t t;
	settings_load(&t);
	CHECK(strlen(t.page_name[2]) == PAGE_NAME_LEN - 1);
}

static void test_indicators(void) {
	klm_ecu_state_t e;
	memset(&e, 0, sizeof(e));
	char text[24];
	CHECK(indicator_count() == 22);
	for (int i = 0; i < indicator_count(); i++) {
		const indicator_t* ind = indicator_at(i);
		CHECK(indicator_get(ind->id) == ind);
		for (int j = 0; j < i; j++) CHECK(indicator_at(j)->id != ind->id);
		CHECK(indicator_state(ind, &e, text, sizeof(text)) == 0);
	}
	e.tc_active = true;
	CHECK(indicator_state(indicator_get(IND_TC_ACTIVE), &e, text, sizeof(text)) == 1);
	CHECK(strcmp(text, "TC intervient") == 0);
	e.cruise_state = 2;
	CHECK(indicator_state(indicator_get(IND_CRUISE), &e, text, sizeof(text)) == 1);
	CHECK(strcmp(text, "Cruise engage") == 0);
	e.cruise_state = 3;
	CHECK(indicator_state(indicator_get(IND_CRUISE), &e, text, sizeof(text)) == 0);
	CHECK(strcmp(text, "Cruise suspendu") == 0);
	CHECK(indicator_state(NULL, &e, text, sizeof(text)) == 0);
}

static void test_gauges_preset(void) {
	dash_settings_t s;
	settings_defaults(&s);
	snprintf(s.page_name[2], PAGE_NAME_LEN, "RONDS");
	settings_preset_gauges(&s, 2);
	const layout_t* l = &s.pages[2];
	CHECK(strcmp(s.page_name[2], "RONDS") == 0); /* the tab name is kept */
	CHECK(l->count == 13 && l->count <= LAYOUT_MAX);
	CHECK(grid_ok(l));
	CHECK(count_type(l, ITEM_TACH) == 1 && count_type(l, ITEM_DIAL) == 4 && count_type(l, ITEM_VALUE) == 8);
	int cells = 0;
	for (int i = 0; i < l->count; i++) {
		const layout_item_t* it = &l->items[i];
		cells += it->w * it->h;
		if (it->type == ITEM_DIAL) {
			CHECK(it->id < CH_COUNT && it->w == 1 && it->h == 2);
		}
	}
	CHECK(cells == GRID_COLS * GRID_ROWS); /* the page is full, nothing overlaps */
	layout_t copy = *l;
	layout_sanitize(&copy);
	CHECK(copy.count == l->count);
	/* the battery dial keeps the channel's default alarms */
	CHECK(l->items[1].id == CH_VBATT && l->items[1].alarm_lo == 12 && l->items[1].alarm_hi == 15.5f);
	settings_preset_gauges(&s, USER_PAGES); /* out of range: ignored */

	/* rev counter shift lights: shown by default (older layouts read 0), the off flag survives a
	   save / load, any other byte goes back to shown */
	int t = -1;
	for (int i = 0; i < l->count; i++) {
		if (l->items[i].type == ITEM_TACH) t = i;
	}
	CHECK(t >= 0 && l->items[t].led == 0);
	s.pages[2].items[t].led = TACH_NO_LEDS;
	settings_save(&s);
	static dash_settings_t r;
	settings_load(&r);
	CHECK(r.pages[2].items[t].led == TACH_NO_LEDS);
	r.pages[2].items[t].led = 9;
	settings_save(&r);
	settings_load(&s);
	CHECK(s.pages[2].items[t].led == 0);
}

static void test_style_values(void) {
	dash_settings_t s;
	settings_defaults(&s);
	g_nvs_len = 0;
	s.flat_style = STYLE_DARK;
	settings_save(&s);
	dash_settings_t r;
	settings_load(&r);
	CHECK(r.flat_style == STYLE_DARK);
	s.flat_style = STYLE_CLASSIC;
	settings_save(&s);
	settings_load(&r);
	CHECK(r.flat_style == STYLE_CLASSIC);
	s.flat_style = STYLE_LAST + 1; /* unknown: back to relief */
	settings_save(&s);
	settings_load(&r);
	CHECK(r.flat_style == STYLE_RELIEF);
	s.flat_style = STYLE_FLAT;
	s.lang = LANG_EN; /* the language is kept */
	settings_save(&s);
	settings_load(&r);
	CHECK(r.lang == LANG_EN);
	s.lang = 4; /* unknown: French */
	settings_save(&s);
	settings_load(&r);
	CHECK(r.lang == LANG_FR);
	lang_set(LANG_FR);
}

int main(void) {
	test_defaults();
	test_gauges_preset();
	test_style_values();
	test_v5_conversion();
	test_indicators();
	printf("settings: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
