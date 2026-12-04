/*
 * KLM Dash UI v3, 800x480, LVGL 9.
 *
 *  +-------------------------------------------------------------------+
 *  | tabs: COURSE MODES TEMP EGT CRUISE DIAG  |  ECU  CEL  CUT         |  56 px
 *  +-------------------------------------------------------------------+
 *  | COURSE: [=========== RPM bar ===========]  [ gear / speed ]       |
 *  |         [tile][tile][tile]                                        |  360 px
 *  |         [tile][tile][tile]   9 tiles, long press = choose value   |
 *  |         [tile][tile][tile]                                        |
 *  |  other pages: MODES, TEMP, EGT, CRUISE, DIAG (swipe or tabs)       |
 *  +-------------------------------------------------------------------+
 *  | LAUNCH | ALS | TC | TC Px | MAP 2 | PIT (hold)                    |  64 px
 *  +-------------------------------------------------------------------+
 *
 * Built-in Montserrat fonts have no accented letters: on-screen text is written without accents.
 */

#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "actions.h"
#include "channels.h"
#include "dash_state.h"
#include "lvgl.h"
#include "settings.h"

#define STATUS_H 56
#define BAR_H 64
#define PAGE_H (BOARD_LCD_V_RES - STATUS_H - BAR_H)
#define PAD 8
#define TILE_RADIUS 16

/* ------------------------------------------------------------------ palette */

#define HEX(x) lv_color_hex(x)
#define C_BG HEX(0x000000)
#define C_TILE HEX(0x16191E)
#define C_PILL HEX(0x1C1F24)
#define C_TEXT HEX(0xFFFFFF)
#define C_DIM HEX(0x888780)
#define C_SUBTLE HEX(0x5F5E5A)
#define C_OK_BG HEX(0x173404)
#define C_OK_FG HEX(0x97C459)
#define C_WARN_BG HEX(0x412402)
#define C_WARN_FG HEX(0xEF9F27)
#define C_ALARM_BG HEX(0x501313)
#define C_ALARM_BORDER HEX(0xE24B4A)
#define C_ALARM_FG HEX(0xF7C1C1)
#define C_RPM_OK HEX(0x1D9E75)
#define C_RPM_WARN HEX(0xEF9F27)
#define C_RPM_SHIFT HEX(0xE24B4A)

typedef struct {
	uint32_t title, bar, border, bar_bg;
} cat_colors_t;

static const cat_colors_t CAT[CAT_COUNT] = {
	[CAT_ENGINE] = { 0x85B7EB, 0x378ADD, 0x185FA5, 0x042C53 },
	[CAT_MIXTURE] = { 0xAFA9EC, 0x7F77DD, 0x534AB7, 0x26215C },
	[CAT_PRESSURE] = { 0x5DCAA5, 0x1D9E75, 0x0F6E56, 0x04342C },
	[CAT_TEMP] = { 0xEF9F27, 0xBA7517, 0x854F0B, 0x412402 },
	[CAT_ELEC] = { 0xB4B2A9, 0x888780, 0x5F5E5A, 0x2C2C2A },
	[CAT_ALS] = { 0xF0997B, 0xD85A30, 0x993C1D, 0x4A1B0C },
	[CAT_FUEL] = { 0x97C459, 0x639922, 0x3B6D11, 0x173404 },
};

static dash_snapshot_t s_snap;
static uint32_t s_tick;
static uint32_t s_now_ms;
#define FLASH_SLOW ((s_now_ms / 200) & 1) /* 2.5 Hz */
#define FLASH_FAST ((s_now_ms / 100) & 1) /* 5 Hz */

/* ------------------------------------------------------------------ small helpers */

static lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
	lv_obj_t* l = lv_label_create(parent);
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, color, 0);
	lv_label_set_text(l, text);
	return l;
}

static lv_obj_t* box(lv_obj_t* parent, lv_color_t bg, int radius) {
	lv_obj_t* o = lv_obj_create(parent);
	lv_obj_set_style_bg_color(o, bg, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(o, 0, 0);
	lv_obj_set_style_radius(o, radius, 0);
	lv_obj_set_style_pad_all(o, 0, 0);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
	return o;
}

static lv_obj_t* row(lv_obj_t* parent, int w, int h, int gap) {
	lv_obj_t* r = lv_obj_create(parent);
	lv_obj_set_size(r, w, h);
	lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(r, 0, 0);
	lv_obj_set_style_pad_all(r, 0, 0);
	lv_obj_set_style_pad_gap(r, gap, 0);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
	return r;
}

/*
 * LVGL re-renders an object on every style or text write, even an identical one, and a style
 * write also recomputes layout. Everything refreshed at 20 Hz therefore goes through these
 * change-only setters.
 */
static void set_text(lv_obj_t* l, const char* text) {
	if (strcmp(lv_label_get_text(l), text) != 0) {
		lv_label_set_text(l, text);
	}
}

static void set_bg(lv_obj_t* o, uint32_t* cache, lv_color_t c, lv_part_t part) {
	const uint32_t v = lv_color_to_u32(c);
	if (*cache != v) {
		*cache = v;
		lv_obj_set_style_bg_color(o, c, part);
	}
}

static void set_fg(lv_obj_t* o, uint32_t* cache, lv_color_t c) {
	const uint32_t v = lv_color_to_u32(c);
	if (*cache != v) {
		*cache = v;
		lv_obj_set_style_text_color(o, c, 0);
	}
}

static void set_border(lv_obj_t* o, uint32_t* cache, lv_color_t c) {
	const uint32_t v = lv_color_to_u32(c);
	if (*cache != v) {
		*cache = v;
		lv_obj_set_style_border_color(o, c, 0);
	}
}

static void fmt_value(char* buf, size_t n, const char* fmt, float v) {
	if (isnan(v)) {
		snprintf(buf, n, "--");
	} else {
		snprintf(buf, n, fmt, (double)v);
	}
}

/* A pill: rounded label that lights up in a colour pair. */
typedef struct {
	lv_obj_t* obj;
	lv_obj_t* text;
	uint32_t bg_cache, fg_cache;
} pill_t;

static pill_t pill(lv_obj_t* parent, const char* text) {
	pill_t p = { 0 };
	p.obj = box(parent, C_PILL, LV_RADIUS_CIRCLE);
	lv_obj_set_size(p.obj, LV_SIZE_CONTENT, 28);
	lv_obj_set_style_pad_hor(p.obj, 12, 0);
	p.text = label(p.obj, &lv_font_montserrat_14, C_DIM, text);
	lv_obj_center(p.text);
	return p;
}

static void pill_set(pill_t* p, bool on, lv_color_t bg, lv_color_t fg) {
	set_bg(p->obj, &p->bg_cache, on ? bg : C_PILL, 0);
	set_fg(p->text, &p->fg_cache, on ? fg : C_SUBTLE);
}

/* ------------------------------------------------------------------ tiles */

typedef struct {
	lv_obj_t* box;
	lv_obj_t* title;
	lv_obj_t* value;
	lv_obj_t* unit;
	lv_obj_t* bar;
	uint8_t channel;
	float alarm_lo, alarm_hi;
	uint32_t bg_cache, border_cache, title_cache, value_cache;
	int8_t hidden; /* -1 unknown */
} tile_t;

static tile_t tile_create(lv_obj_t* parent, int w, int h, const lv_font_t* value_font) {
	tile_t t = { 0 };
	t.hidden = -1;
	t.box = box(parent, C_TILE, TILE_RADIUS);
	lv_obj_set_size(t.box, w, h);
	lv_obj_set_style_border_width(t.box, 2, 0);
	lv_obj_set_style_pad_all(t.box, 8, 0);
	lv_obj_set_style_pad_left(t.box, 12, 0);

	t.title = label(t.box, &lv_font_montserrat_14, C_DIM, "");
	lv_obj_align(t.title, LV_ALIGN_TOP_LEFT, 0, 0);
	t.unit = label(t.box, &lv_font_montserrat_14, C_DIM, "");
	lv_obj_align(t.unit, LV_ALIGN_TOP_RIGHT, 0, 0);
	t.value = label(t.box, value_font, C_TEXT, "--");
	lv_obj_align(t.value, LV_ALIGN_LEFT_MID, 0, 4);

	t.bar = lv_bar_create(t.box);
	lv_obj_set_size(t.bar, LV_PCT(100), 6);
	lv_obj_align(t.bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_bar_set_range(t.bar, 0, 100);
	lv_obj_set_style_radius(t.bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(t.bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	return t;
}

static void tile_bind(tile_t* t, uint8_t channel, float alarm_lo, float alarm_hi) {
	const channel_t* c = channel_get(channel);
	const cat_colors_t* k = &CAT[c->cat];
	t->channel = channel;
	t->alarm_lo = alarm_lo;
	t->alarm_hi = alarm_hi;
	lv_label_set_text(t->title, c->name);
	lv_label_set_text(t->unit, c->unit);
	lv_obj_set_style_text_color(t->title, HEX(k->title), 0);
	lv_obj_set_style_border_color(t->box, HEX(k->border), 0);
	t->title_cache = lv_color_to_u32(HEX(k->title));
	t->border_cache = lv_color_to_u32(HEX(k->border));
	lv_obj_set_style_bg_color(t->bar, HEX(k->bar_bg), LV_PART_MAIN);
	lv_obj_set_style_bg_color(t->bar, HEX(k->bar), LV_PART_INDICATOR);
}

static bool tile_alarm(const tile_t* t, float v) {
	if (isnan(v)) {
		return false;
	}
	bool lo = !isnan(t->alarm_lo) && v < t->alarm_lo;
	/* Low oil pressure only means something once the engine is above idle. */
	if (t->channel == CH_OIL_PRESS && !(s_snap.ecu.rpm > 1500)) {
		lo = false;
	}
	const bool hi = !isnan(t->alarm_hi) && v > t->alarm_hi;
	return lo || hi;
}

static void tile_update(tile_t* t, bool hide_if_absent) {
	const channel_t* c = channel_get(t->channel);
	/* alarms compare in stored units (kPa, lambda); text and bar use the display units */
	const float vb = channel_base(t->channel)->get(&s_snap.ecu);
	const float v = channel_to_display(t->channel, vb);

	if (hide_if_absent) {
		const int8_t hide = isnan(v) ? 1 : 0;
		if (hide != t->hidden) {
			t->hidden = hide;
			if (hide) {
				lv_obj_add_flag(t->box, LV_OBJ_FLAG_HIDDEN);
			} else {
				lv_obj_remove_flag(t->box, LV_OBJ_FLAG_HIDDEN);
			}
		}
		if (hide) {
			return;
		}
	}

	char buf[24];
	fmt_value(buf, sizeof(buf), c->fmt, v);
	set_text(t->value, buf);

	const float frac = isnan(v) ? 0 : (v - c->min) / (c->max - c->min);
	lv_bar_set_value(t->bar, (int32_t)(fminf(fmaxf(frac, 0), 1) * 100), LV_ANIM_OFF);

	const bool alarm = tile_alarm(t, vb);
	/* An alarm tile flashes: solid red, then outlined, at 2.5 Hz. */
	const bool flash = alarm && FLASH_SLOW;
	set_bg(t->box, &t->bg_cache, alarm && !flash ? C_ALARM_BG : C_TILE, 0);
	set_border(t->box, &t->border_cache, alarm ? C_ALARM_BORDER : HEX(CAT[c->cat].border));
	set_fg(t->title, &t->title_cache, alarm ? C_ALARM_FG : HEX(CAT[c->cat].title));
	set_fg(t->value, &t->value_cache, isnan(v) || !s_snap.ecu_link_ok ? C_SUBTLE : C_TEXT);
}

/* ------------------------------------------------------------------ status bar + pages */

static lv_obj_t* s_tabview;
enum { PAGE_COURSE, PAGE_MODES, PAGE_TEMP, PAGE_EGT, PAGE_CRUISE, PAGE_DIAG, PAGE_COUNT };
static const char* PAGE_NAMES[PAGE_COUNT] = { "COURSE", "MODES", "TEMP", "EGT", "CRUISE", "DIAG" };

/*
 * Top bar: page tabs on the left, as one segmented strip of large targets (about 88 x 46 px,
 * reacting on press so a finger sliding in a moving car still switches); ECU state and the two
 * alerts that matter while driving on the right. LAUNCH / ALS state lives on their own buttons
 * in the bottom bar (ring colour), so it is not repeated here.
 */
#define TAB_W 88
#define TAB_H 46
#define TAB_ACTIVE_BG HEX(0x185FA5)

typedef struct {
	lv_obj_t* obj;
	lv_obj_t* text;
	uint32_t bg_cache, fg_cache;
} tab_t;
static tab_t s_tabs[PAGE_COUNT];
static pill_t st_ecu, st_cel, st_cut;

static void update_status_bar(void);

static void tab_cb(lv_event_t* e) {
	const uint32_t page = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
	lv_tabview_set_active(s_tabview, page, LV_ANIM_OFF);
	update_status_bar(); /* highlight the new tab now, not at the next 10 Hz refresh */
}

static pill_t status_pill(lv_obj_t* parent, const char* text, int w) {
	pill_t p = pill(parent, text);
	lv_obj_set_size(p.obj, w, 36);
	lv_obj_set_style_pad_hor(p.obj, 0, 0);
	lv_obj_set_style_text_font(p.text, &lv_font_montserrat_16, 0);
	return p;
}

static lv_obj_t* s_status_bar;

static void create_status_bar(lv_obj_t* scr) {
	lv_obj_t* bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, STATUS_H, 6);
	s_status_bar = bar;
	lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	lv_obj_t* strip = box(bar, C_PILL, TAB_H / 2 + 4);
	lv_obj_set_size(strip, LV_SIZE_CONTENT, TAB_H + 8);
	lv_obj_set_style_pad_all(strip, 4, 0);
	lv_obj_set_style_pad_gap(strip, 2, 0);
	lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
	lv_obj_remove_flag(strip, LV_OBJ_FLAG_SCROLLABLE);
	for (int i = 0; i < PAGE_COUNT; i++) {
		tab_t* t = &s_tabs[i];
		t->obj = box(strip, C_PILL, TAB_H / 2);
		lv_obj_set_size(t->obj, TAB_W, TAB_H);
		lv_obj_add_flag(t->obj, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_ext_click_area(t->obj, 6); /* reaches the screen edge and the strip gaps */
		lv_obj_add_event_cb(t->obj, tab_cb, LV_EVENT_PRESSED, (void*)(uintptr_t)i);
		t->text = label(t->obj, &lv_font_montserrat_16, C_DIM, PAGE_NAMES[i]);
		lv_obj_center(t->text);
	}

	lv_obj_t* spacer = lv_obj_create(bar);
	lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(spacer, 0, 0);
	lv_obj_set_height(spacer, 1);
	lv_obj_set_flex_grow(spacer, 1);

	st_ecu = status_pill(bar, "ECU", 92);
	st_cel = status_pill(bar, "CEL", 56);
	st_cut = status_pill(bar, "CUT", 56);
}

static void update_status_bar(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	/* one pill, four states: DEMO / ECU OK / LIEN (ECU heard, our commands not acknowledged) / ECU -- */
	if (s_snap.demo) {
		set_text(st_ecu.text, "DEMO");
		pill_set(&st_ecu, true, HEX(0x26215C), HEX(0xCECBF6));
	} else if (!s_snap.ecu_link_ok) {
		set_text(st_ecu.text, "ECU --");
		pill_set(&st_ecu, true, C_ALARM_BG, C_ALARM_FG);
	} else if (!e->dash_link_ok) {
		set_text(st_ecu.text, "LIEN");
		pill_set(&st_ecu, true, C_WARN_BG, C_WARN_FG);
	} else {
		set_text(st_ecu.text, "ECU OK");
		pill_set(&st_ecu, true, C_OK_BG, C_OK_FG);
	}
	pill_set(&st_cel, e->check_engine, C_WARN_BG, C_WARN_FG);
	pill_set(&st_cut, e->cut_active && FLASH_SLOW, C_ALARM_BG, C_ALARM_FG);

	const uint32_t active = lv_tabview_get_tab_active(s_tabview);
	for (int i = 0; i < PAGE_COUNT; i++) {
		const bool on = i == (int)active;
		set_bg(s_tabs[i].obj, &s_tabs[i].bg_cache, on ? TAB_ACTIVE_BG : C_PILL, 0);
		set_fg(s_tabs[i].text, &s_tabs[i].fg_cache, on ? C_TEXT : C_DIM);
	}
}

/* ------------------------------------------------------------------ COURSE page */

#include "ui_course_part.inc"

/* ------------------------------------------------------------------ MODES page */

static pill_t m_flags[10];
static tile_t m_tiles[5];
static const uint8_t M_TILE_CH[5] = { CH_ALS_TIME, CH_ALS_CUT, CH_ALS_TIMING, CH_BOOST_TARGET, CH_TC_TRIM };
static const char* M_FLAG_NAMES[10] = {
	"ALS tune", "ALS switch", "ALS actif", "ALS idle", "ALS temps max",
	"Launch arme", "Launch actif", "Flat shift", "TC actif", "TC intervient",
};

static void create_modes(lv_obj_t* page) {
	lv_obj_t* flags = row(page, BOARD_LCD_H_RES - 2 * PAD, 76, 8);
	lv_obj_align(flags, LV_ALIGN_TOP_MID, 0, 4);
	for (int i = 0; i < 10; i++) {
		m_flags[i] = pill(flags, M_FLAG_NAMES[i]);
		lv_obj_set_height(m_flags[i].obj, 32);
	}
	lv_obj_t* grid = row(page, BOARD_LCD_H_RES - 2 * PAD, 250, PAD);
	lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, -PAD);
	for (int i = 0; i < 5; i++) {
		m_tiles[i] = tile_create(grid, 251, 115, &lv_font_montserrat_36);
		const channel_t* c = channel_get(M_TILE_CH[i]);
		tile_bind(&m_tiles[i], M_TILE_CH[i], c->alarm_lo, c->alarm_hi);
	}
}

static void update_modes(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const bool on[10] = {
		e->als_enabled, e->als_switch, e->als_active, e->als_armed_idle, e->als_timed_out,
		e->launch_armed, e->launch_active, e->flat_shift, e->tc_enabled, e->tc_active,
	};
	for (int i = 0; i < 10; i++) {
		const bool warn = (i == 4 || i == 9);
		if (i < 5) {
			pill_set(&m_flags[i], on[i], warn ? C_WARN_BG : HEX(0x4A1B0C), warn ? C_WARN_FG : HEX(0xF0997B));
		} else {
			pill_set(&m_flags[i], on[i], warn ? C_WARN_BG : HEX(0x0C447C), warn ? C_WARN_FG : HEX(0xB5D4F4));
		}
	}
	for (int i = 0; i < 5; i++) {
		tile_update(&m_tiles[i], false);
	}
}

/* ------------------------------------------------------------------ TEMP + EGT pages */

static tile_t t_tiles[KLM_TEMP_COUNT];
static tile_t e_tiles[KLM_EGT_COUNT];

static void create_temps(lv_obj_t* page) {
	lv_obj_t* grid = row(page, BOARD_LCD_H_RES - 2 * PAD, PAGE_H - PAD, PAD);
	lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 4);
	for (int i = 0; i < KLM_TEMP_COUNT; i++) {
		t_tiles[i] = tile_create(grid, 150, 110, &lv_font_montserrat_28);
		const uint8_t ch = CH_T_CLT + i;
		tile_bind(&t_tiles[i], ch, channel_get(ch)->alarm_lo, channel_get(ch)->alarm_hi);
	}
}

static void create_egt(lv_obj_t* page) {
	lv_obj_t* grid = row(page, BOARD_LCD_H_RES - 2 * PAD, PAGE_H - PAD, PAD);
	lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 4);
	for (int i = 0; i < KLM_EGT_COUNT; i++) {
		e_tiles[i] = tile_create(grid, 190, 150, &lv_font_montserrat_36);
		const uint8_t ch = CH_EGT1 + i;
		tile_bind(&e_tiles[i], ch, channel_get(ch)->alarm_lo, channel_get(ch)->alarm_hi);
	}
}

/* ------------------------------------------------------------------ CRUISE page */

static lv_obj_t* cruise_state_label;
static lv_obj_t* cruise_target_label;

static void pulse_cb(lv_event_t* e) {
	dash_state_pulse((uint8_t)(uintptr_t)lv_event_get_user_data(e), dash_now_ms());
}

static void hold_cb(lv_event_t* e) {
	const uint8_t bit = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
	dash_state_set_held(bit, lv_event_get_code(e) == LV_EVENT_PRESSED);
}

static void add_hold(lv_obj_t* b, uint8_t bit) {
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_PRESSED, (void*)(uintptr_t)bit);
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_RELEASED, (void*)(uintptr_t)bit);
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_PRESS_LOST, (void*)(uintptr_t)bit);
}

static void create_cruise(lv_obj_t* page) {
	lv_obj_t* head = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(head, BOARD_LCD_H_RES - 2 * PAD, 100);
	lv_obj_align(head, LV_ALIGN_TOP_MID, 0, 4);
	cruise_state_label = label(head, &lv_font_montserrat_28, HEX(0x85B7EB), "CRUISE OFF");
	lv_obj_align(cruise_state_label, LV_ALIGN_LEFT_MID, 20, 0);
	cruise_target_label = label(head, &lv_font_montserrat_36, C_TEXT, "--- km/h");
	lv_obj_align(cruise_target_label, LV_ALIGN_RIGHT_MID, -20, 0);

	lv_obj_t* grid = row(page, BOARD_LCD_H_RES - 2 * PAD, 220, 12);
	lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, -PAD);
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	static const struct { const char* text; uint8_t bit; } b[] = {
		{ "ON", KLM_BTN_CRUISE_ENABLE }, { "SET", KLM_BTN_CRUISE_SET }, { "RES", KLM_BTN_CRUISE_RESUME },
		{ "+", KLM_BTN_CRUISE_INC }, { "-", KLM_BTN_CRUISE_DEC }, { "OFF", KLM_BTN_CRUISE_OFF },
	};
	for (size_t i = 0; i < sizeof(b) / sizeof(b[0]); i++) {
		lv_obj_t* btn = pill_button(grid, b[i].text, 175, 90, HEX(0x042C53));
		lv_obj_add_event_cb(btn, pulse_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)b[i].bit);
	}
	lv_obj_t* pit2 = pill_button(grid, "PIT 2", 175, 90, HEX(0x412402));
	add_hold(pit2, KLM_BTN_PIT2);
	lv_obj_t* pit3 = pill_button(grid, "PIT 3", 175, 90, HEX(0x412402));
	add_hold(pit3, KLM_BTN_PIT3);
}

static void update_cruise(void) {
	static const char* states[] = { "CRUISE OFF", "CRUISE ARME", "CRUISE ENGAGE", "CRUISE SUSPENDU" };
	const klm_ecu_state_t* e = &s_snap.ecu;
	set_text(cruise_state_label, e->cruise_state < 4 ? states[e->cruise_state] : "CRUISE ?");
	char buf[24];
	fmt_value(buf, sizeof(buf), "%.0f km/h", e->cruise_target_kph);
	set_text(cruise_target_label, buf);
}

/* ------------------------------------------------------------------ DIAG page */

static lv_obj_t* diag_label;
static lv_obj_t* demo_switch;

static void demo_cb(lv_event_t* e) {
	const bool on = lv_obj_has_state(demo_switch, LV_STATE_CHECKED);
	(void)e;
	dash_state_set_demo(on);
	settings()->demo = on;
	settings_save(settings());
}

static bool s_fps_shown;

/*
 * The LVGL perf monitor is a label on the system layer, created once with the display.
 * lv_sysmon_show_performance() would create a second one (and a second timer), so toggle the
 * existing label's visibility instead.
 */
static void fps_set_visible(bool on) {
	lv_obj_t* sys = lv_layer_sys();
	const uint32_t n = lv_obj_get_child_count(sys);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t* c = lv_obj_get_child(sys, (int32_t)i);
		if (on) {
			lv_obj_remove_flag(c, LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static void fps_cb(lv_event_t* e) {
	s_fps_shown = !s_fps_shown;
	fps_set_visible(s_fps_shown);
	lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), s_fps_shown ? "Cacher FPS" : "Afficher FPS");
}

static lv_obj_t* s_unit_btn[3];
static const float STOICH_PRESETS[4] = { 14.7f, 14.1f, 9.8f, 6.4f }; /* essence, E10, E85, methanol */

static void unit_labels_refresh(void) {
	char buf[32];
	const dash_settings_t* st = settings();
	snprintf(buf, sizeof(buf), "Pression %s", channels_pressure_unit_name(st->pressure_unit));
	lv_label_set_text(lv_obj_get_child(s_unit_btn[0], 0), buf);
	lv_label_set_text(lv_obj_get_child(s_unit_btn[1], 0), st->mixture_unit == MIXTURE_AFR ? "Melange AFR" : "Melange lambda");
	snprintf(buf, sizeof(buf), "Stoech %.1f", (double)st->stoich);
	lv_label_set_text(lv_obj_get_child(s_unit_btn[2], 0), buf);
	if (st->mixture_unit == MIXTURE_AFR) {
		lv_obj_remove_state(s_unit_btn[2], LV_STATE_DISABLED);
		lv_obj_set_style_bg_opa(s_unit_btn[2], LV_OPA_COVER, 0);
	} else {
		lv_obj_add_state(s_unit_btn[2], LV_STATE_DISABLED);
		lv_obj_set_style_bg_opa(s_unit_btn[2], LV_OPA_40, 0);
	}
}

/* 0 pressure kPa -> bar -> psi, 1 lambda <-> AFR, 2 stoich preset */
static void unit_cb(lv_event_t* e) {
	dash_settings_t* st = settings();
	switch ((int)(uintptr_t)lv_event_get_user_data(e)) {
	case 0:
		st->pressure_unit = (st->pressure_unit + 1) % PRESSURE_UNIT_COUNT;
		break;
	case 1:
		st->mixture_unit = st->mixture_unit == MIXTURE_AFR ? MIXTURE_LAMBDA : MIXTURE_AFR;
		break;
	default: {
		int i = 0;
		while (i < 4 && fabsf(STOICH_PRESETS[i] - st->stoich) > 0.05f) i++;
		st->stoich = STOICH_PRESETS[(i + 1) % 4];
		break;
	}
	}
	settings_apply_units(st);
	settings_save(st);
	unit_labels_refresh();
	/* titles, units and formats changed: rebind the tiles that show converted channels */
	for (int i = 0; i < 5; i++) {
		const channel_t* c = channel_get(M_TILE_CH[i]);
		tile_bind(&m_tiles[i], M_TILE_CH[i], c->alarm_lo, c->alarm_hi);
	}
	rebuild_course();
}

static void edit_course_cb(lv_event_t* e) {
	(void)e;
	enter_edit();
}

static void create_diag(lv_obj_t* page) {
	lv_obj_t* card = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(card, 500, PAGE_H - 2 * PAD);
	lv_obj_align(card, LV_ALIGN_TOP_LEFT, PAD, 4);
	lv_obj_set_style_pad_all(card, 14, 0);
	diag_label = label(card, &lv_font_montserrat_16, C_TEXT, "");

	/* display units */
	lv_obj_t* units = row(card, 470, 52, 8);
	lv_obj_align(units, LV_ALIGN_BOTTOM_LEFT, 0, 0);
	lv_obj_set_flex_flow(units, LV_FLEX_FLOW_ROW);
	s_unit_btn[0] = pill_button(units, "", 150, 50, HEX(0x042C53));
	s_unit_btn[1] = pill_button(units, "", 150, 50, HEX(0x042C53));
	s_unit_btn[2] = pill_button(units, "", 150, 50, HEX(0x042C53));
	for (int i = 0; i < 3; i++) {
		lv_obj_set_style_text_font(lv_obj_get_child(s_unit_btn[i], 0), &lv_font_montserrat_16, 0);
		lv_obj_add_event_cb(s_unit_btn[i], unit_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
	}
	lv_obj_t* ut = label(card, &lv_font_montserrat_14, C_DIM, "Unites d'affichage (touche pour changer)");
	lv_obj_align(ut, LV_ALIGN_BOTTOM_LEFT, 0, -58);
	unit_labels_refresh();

	lv_obj_t* side = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(side, BOARD_LCD_H_RES - 500 - 3 * PAD, PAGE_H - 2 * PAD);
	lv_obj_align(side, LV_ALIGN_TOP_RIGHT, -PAD, 4);
	lv_obj_set_style_pad_all(side, 14, 0);
	lv_obj_set_flex_flow(side, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(side, 14, 0);

	label(side, &lv_font_montserrat_20, C_TEXT, "Mode demo");
	label(side, &lv_font_montserrat_14, C_DIM, "Valeurs simulees, sans ECU");
	demo_switch = lv_switch_create(side);
	lv_obj_set_size(demo_switch, 90, 46);
	lv_obj_set_style_bg_color(demo_switch, HEX(0x534AB7), LV_PART_INDICATOR | LV_STATE_CHECKED);
	if (settings()->demo) {
		lv_obj_add_state(demo_switch, LV_STATE_CHECKED);
	}
	lv_obj_add_event_cb(demo_switch, demo_cb, LV_EVENT_VALUE_CHANGED, NULL);

	label(side, &lv_font_montserrat_14, C_DIM, "Ou appui long sur une tuile\nde la page COURSE");
	lv_obj_t* edit = pill_button(side, "Modifier COURSE", 230, 52, HEX(0x042C53));
	lv_obj_add_event_cb(edit, edit_course_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t* fps = pill_button(side, "Afficher FPS", 230, 52, C_PILL);
	lv_obj_add_event_cb(fps, fps_cb, LV_EVENT_CLICKED, NULL);
}

static const char* on_off(bool b) {
	return b ? "ON" : "off";
}

static void update_diag(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	char dtc[64] = "";
	size_t n = 0;
	for (int i = 0; i < KLM_DTC_MAX && n + 8 < sizeof(dtc); i++) {
		if (e->dtc[i] != 0) {
			n += snprintf(dtc + n, sizeof(dtc) - n, "%u ", e->dtc[i]);
		}
	}
	const bool proto_ok = e->proto_major == KLM_PROTOCOL_MAJOR;
	static char text[512];
	snprintf(text, sizeof(text),
		"Carte : %s\n"
		"Protocole ECU %u.%u  %s\n"
		"Firmware ECU %lu   uptime %u s\n"
		"Codes defaut (%u) : %s\n"
		"Coupure essence %u   allumage %u\n"
		"RX %lu   CRC %lu   compteur %lu\n"
		"TX %lu   erreurs %lu  %s\n"
		"Ventilos %s/%s  pompe %s  DFCO %s",
		BOARD_NAME,
		e->proto_major, e->proto_minor, e->seen[KLM_IDENT] ? (proto_ok ? "OK" : "INCOMPATIBLE") : "(attente)",
		(unsigned long)e->fw_version, e->uptime_s,
		e->dtc_count, n ? dtc : "aucun",
		e->fuel_cut_code, e->spark_cut_code,
		(unsigned long)e->rx_good, (unsigned long)e->rx_crc_errors, (unsigned long)e->rx_counter_errors,
		(unsigned long)s_snap.tx_count, (unsigned long)s_snap.tx_errors, s_snap.bus_off ? "BUS-OFF" : "",
		on_off(e->fan1), on_off(e->fan2), on_off(e->fuel_pump), on_off(e->dfco));
	set_text(diag_label, text);
}

/* ------------------------------------------------------------------ refresh + build */

static void refresh_cb(lv_timer_t* t) {
	(void)t;
	s_tick++;
	s_now_ms = dash_now_ms();
	dash_state_snapshot(&s_snap, s_now_ms);

	/*
	 * The RPM bar moves at 40 Hz. Digits, colours and the other pages refresh at 10 Hz:
	 * faster is unreadable and only costs rendering time.
	 */
	const bool slow = (s_tick % 4) == 0;
	const uint32_t page = lv_tabview_get_tab_active(s_tabview);

	if (page == PAGE_COURSE) {
		/*
		 * Edit mode: values refresh once a second and the rev bar stands still, so dragging
		 * gets the CPU (13 FPS with live values, measured 2026-12-04).
		 */
		if (!s_editing) {
			update_course(slow);
		} else if (s_tick % 40 == 0) {
			update_course(true);
		}
	}
	if (!slow) {
		return;
	}

	update_status_bar();
	update_button_bar();
	switch (page) {
	case PAGE_MODES: update_modes(); break;
	case PAGE_TEMP:
		for (int i = 0; i < KLM_TEMP_COUNT; i++) tile_update(&t_tiles[i], true);
		break;
	case PAGE_EGT:
		for (int i = 0; i < KLM_EGT_COUNT; i++) tile_update(&e_tiles[i], true);
		break;
	case PAGE_CRUISE: update_cruise(); break;
	case PAGE_DIAG: update_diag(); break;
	default: break;
	}
}

static lv_obj_t* add_page(const char* name) {
	lv_obj_t* p = lv_tabview_add_tab(s_tabview, name);
	lv_obj_set_style_pad_all(p, 0, 0);
	lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
	return p;
}

void ui_create(void) {
	lv_obj_t* scr = lv_screen_active();
	lv_obj_set_style_bg_color(scr, C_BG, 0);
	lv_obj_set_style_text_color(scr, C_TEXT, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	s_tabview = lv_tabview_create(scr);
	lv_obj_set_size(s_tabview, BOARD_LCD_H_RES, PAGE_H);
	lv_obj_align(s_tabview, LV_ALIGN_TOP_MID, 0, STATUS_H);
	lv_obj_set_style_bg_color(s_tabview, C_BG, 0);
	lv_tabview_set_tab_bar_size(s_tabview, 0);
	lv_obj_add_flag(lv_tabview_get_tab_bar(s_tabview), LV_OBJ_FLAG_HIDDEN);

	create_course(add_page(PAGE_NAMES[PAGE_COURSE]));
	create_modes(add_page(PAGE_NAMES[PAGE_MODES]));
	create_temps(add_page(PAGE_NAMES[PAGE_TEMP]));
	create_egt(add_page(PAGE_NAMES[PAGE_EGT]));
	create_cruise(add_page(PAGE_NAMES[PAGE_CRUISE]));
	create_diag(add_page(PAGE_NAMES[PAGE_DIAG]));

	create_status_bar(scr);
	create_edit_bar(scr);
	create_button_bar(scr);

	/* 40 Hz: the panel itself tops out near 39 Hz (16 MHz pixel clock, 820 x 500 total). */
	lv_timer_create(refresh_cb, 25, NULL);

	/* hidden by default: it sat on the 6th bottom-bar button. DIAG > Afficher FPS. */
	fps_set_visible(false);
}
