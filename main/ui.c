/*
 * KLM Dash UI v2, 800x480, LVGL 9.
 *
 *  +-------------------------------------------------------------------+
 *  | status pills: ECU LIEN CEL CUT LAUNCH ALS (DEMO)  |  page pills    |  40 px
 *  +-------------------------------------------------------------------+
 *  | COURSE: [=========== RPM bar ===========]  [ gear / speed ]       |
 *  |         [tile][tile][tile]                                        |  376 px
 *  |         [tile][tile][tile]   9 tiles, long press = choose value   |
 *  |         [tile][tile][tile]                                        |
 *  |  other pages: MODES, TEMP, EGT, CRUISE, DIAG (swipe or pills)     |
 *  +-------------------------------------------------------------------+
 *  | LAUNCH | ALS | TC | TC Px | MAP 2 | PIT (hold)                    |  64 px
 *  +-------------------------------------------------------------------+
 *
 * Built-in Montserrat fonts have no accented letters: on-screen text is written without accents.
 */

#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "channels.h"
#include "dash_state.h"
#include "lvgl.h"
#include "settings.h"

#define STATUS_H 40
#define BAR_H 64
#define PAGE_H (BOARD_LCD_V_RES - STATUS_H - BAR_H)
#define PAD 8
#define TILE_RADIUS 16

/* ------------------------------------------------------------------ palette */

#define HEX(x) lv_color_hex(x)
#define C_BG HEX(0x000000) /* pure black: baked dial images have black corners */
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
	const float v = c->get(&s_snap.ecu);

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

	const bool alarm = tile_alarm(t, v);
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
static pill_t s_page_pills[PAGE_COUNT];
static pill_t st_ecu, st_link, st_cel, st_cut, st_launch, st_als, st_demo;

static void page_pill_cb(lv_event_t* e) {
	const uint32_t page = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
	lv_tabview_set_active(s_tabview, page, LV_ANIM_ON);
}

static void create_status_bar(lv_obj_t* scr) {
	lv_obj_t* bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, STATUS_H, 6);
	lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	st_ecu = pill(bar, "ECU");
	st_link = pill(bar, "LIEN");
	st_cel = pill(bar, "CEL");
	st_cut = pill(bar, "CUT");
	st_launch = pill(bar, "LAUNCH");
	st_als = pill(bar, "ALS");
	st_demo = pill(bar, "DEMO");

	lv_obj_t* spacer = lv_obj_create(bar);
	lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(spacer, 0, 0);
	lv_obj_set_height(spacer, 1);
	lv_obj_set_flex_grow(spacer, 1);

	for (int i = 0; i < PAGE_COUNT; i++) {
		s_page_pills[i] = pill(bar, PAGE_NAMES[i]);
		lv_obj_add_flag(s_page_pills[i].obj, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(s_page_pills[i].obj, page_pill_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
	}
}

static void update_status_bar(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	if (s_snap.ecu_link_ok) {
		pill_set(&st_ecu, true, C_OK_BG, C_OK_FG);
	} else {
		pill_set(&st_ecu, true, C_ALARM_BG, C_ALARM_FG);
	}
	pill_set(&st_link, s_snap.ecu_link_ok && e->dash_link_ok, C_OK_BG, C_OK_FG);
	pill_set(&st_cel, e->check_engine, C_WARN_BG, C_WARN_FG);
	pill_set(&st_cut, e->cut_active, C_ALARM_BG, C_ALARM_FG);
	pill_set(&st_launch, e->launch_active || e->launch_armed, HEX(0x0C447C), HEX(0xB5D4F4));
	pill_set(&st_als, e->als_active || e->als_switch, HEX(0x4A1B0C), HEX(0xF0997B));
	static int8_t demo_shown = -1;
	if (demo_shown != (int8_t)s_snap.demo) {
		demo_shown = (int8_t)s_snap.demo;
		if (s_snap.demo) {
			lv_obj_remove_flag(st_demo.obj, LV_OBJ_FLAG_HIDDEN);
			pill_set(&st_demo, true, HEX(0x26215C), HEX(0xCECBF6));
		} else {
			lv_obj_add_flag(st_demo.obj, LV_OBJ_FLAG_HIDDEN);
		}
	}

	const uint32_t active = lv_tabview_get_tab_active(s_tabview);
	for (int i = 0; i < PAGE_COUNT; i++) {
		const bool on = i == (int)active;
		set_bg(s_page_pills[i].obj, &s_page_pills[i].bg_cache, on ? HEX(0x2C2C2A) : C_PILL, 0);
		set_fg(s_page_pills[i].text, &s_page_pills[i].fg_cache, on ? C_TEXT : C_DIM);
	}
}

/* ------------------------------------------------------------------ COURSE page */

#define TOP_H 84
#define GEAR_W 150
#define GRID_TILE_W ((BOARD_LCD_H_RES - 2 * PAD - 2 * PAD) / 3)
#define GRID_TILE_H ((PAGE_H - TOP_H - PAD - PAD - 2 * PAD) / 3)

static lv_obj_t *rpm_bar, *rpm_value, *rpm_limit, *gear_value, *speed_value;
static tile_t s_tiles[SETTINGS_TILE_COUNT];

static void open_editor(int tile_index);

static void tile_long_press_cb(lv_event_t* e) {
	open_editor((int)(uintptr_t)lv_event_get_user_data(e));
}

static lv_obj_t* s_tiles_root;
static lv_obj_t* s_gauges_root;
static void create_gauges(lv_obj_t* root);

static lv_obj_t* page_root(lv_obj_t* page) {
	lv_obj_t* r = lv_obj_create(page);
	lv_obj_set_size(r, BOARD_LCD_H_RES, PAGE_H);
	lv_obj_set_style_bg_opa(r, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(r, 0, 0);
	lv_obj_set_style_pad_all(r, 0, 0);
	lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
	return r;
}

static void create_course(lv_obj_t* course_page) {
	s_tiles_root = page_root(course_page);
	s_gauges_root = page_root(course_page);
	create_gauges(s_gauges_root);
	lv_obj_t* page = s_tiles_root;

	/* RPM bar */
	lv_obj_t* rpm_box = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(rpm_box, BOARD_LCD_H_RES - 2 * PAD - GEAR_W - PAD, TOP_H);
	lv_obj_align(rpm_box, LV_ALIGN_TOP_LEFT, PAD, 0);
	lv_obj_set_style_pad_all(rpm_box, 10, 0);

	rpm_value = label(rpm_box, &lv_font_montserrat_28, C_TEXT, "----");
	lv_obj_align(rpm_value, LV_ALIGN_TOP_LEFT, 4, -4);
	rpm_limit = label(rpm_box, &lv_font_montserrat_14, C_DIM, "tr/min");
	lv_obj_align(rpm_limit, LV_ALIGN_TOP_RIGHT, 0, 0);

	rpm_bar = lv_bar_create(rpm_box);
	lv_obj_set_size(rpm_bar, LV_PCT(100), 30);
	lv_obj_align(rpm_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_bar_set_range(rpm_bar, 0, 8000);
	lv_obj_set_style_bg_color(rpm_bar, C_PILL, LV_PART_MAIN);
	lv_obj_set_style_radius(rpm_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(rpm_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);

	/* Gear + speed */
	lv_obj_t* gear_box = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(gear_box, GEAR_W, TOP_H);
	lv_obj_align(gear_box, LV_ALIGN_TOP_RIGHT, -PAD, 0);
	gear_value = label(gear_box, &lv_font_montserrat_48, C_TEXT, "N");
	lv_obj_align(gear_value, LV_ALIGN_LEFT_MID, 18, 0);
	speed_value = label(gear_box, &lv_font_montserrat_20, HEX(0x5DCAA5), "---");
	lv_obj_align(speed_value, LV_ALIGN_TOP_RIGHT, -12, 18);
	lv_obj_t* kmh = label(gear_box, &lv_font_montserrat_14, C_DIM, "km/h");
	lv_obj_align(kmh, LV_ALIGN_BOTTOM_RIGHT, -12, -16);

	/* 3x3 customisable tiles */
	lv_obj_t* grid = row(page, BOARD_LCD_H_RES - 2 * PAD, PAGE_H - TOP_H - PAD - PAD, PAD);
	lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, TOP_H + PAD);
	for (int i = 0; i < SETTINGS_TILE_COUNT; i++) {
		s_tiles[i] = tile_create(grid, GRID_TILE_W, GRID_TILE_H, &lv_font_montserrat_36);
		const tile_cfg_t* cfg = &settings()->tiles[i];
		tile_bind(&s_tiles[i], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
		lv_obj_add_flag(s_tiles[i].box, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(s_tiles[i].box, tile_long_press_cb, LV_EVENT_LONG_PRESSED, (void*)(uintptr_t)i);
	}
}

static const char* gear_text(int8_t gear) {
	static char buf[4];
	if (gear < 0) return "R";
	if (gear == 0) return "N";
	snprintf(buf, sizeof(buf), "%d", gear);
	return buf;
}

static void update_course(bool slow) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	const float max_rpm = (isnan(e->rev_limit_rpm) || e->rev_limit_rpm < 1000) ? 8000 : e->rev_limit_rpm;

	static int32_t rpm_range_cache;
	if (rpm_range_cache != (int32_t)max_rpm) {
		rpm_range_cache = (int32_t)max_rpm;
		lv_bar_set_range(rpm_bar, 0, rpm_range_cache);
	}
	/* 25 rpm steps: no visible difference, far fewer redraws of the bar */
	lv_bar_set_value(rpm_bar, ((int32_t)fminf(rpm, max_rpm) / 25) * 25, LV_ANIM_OFF);

	static uint32_t rpm_color_cache;
	lv_color_t c = C_RPM_OK;
	if (e->shift_light || e->cut_active) {
		/* Shift light: the bar flashes red at 5 Hz. */
		c = FLASH_FAST ? C_RPM_SHIFT : HEX(0x501313);
	} else if (rpm > max_rpm - 1500) {
		c = C_RPM_WARN;
	}
	set_bg(rpm_bar, &rpm_color_cache, c, LV_PART_INDICATOR);

	if (!slow) {
		return;
	}
	char buf[32];
	/* displayed rpm in 10 rpm steps */
	fmt_value(buf, sizeof(buf), "%.0f", isnan(e->rpm) ? NAN : roundf(e->rpm / 10) * 10);
	set_text(rpm_value, buf);
	snprintf(buf, sizeof(buf), "tr/min   limite %d", (int)max_rpm);
	set_text(rpm_limit, buf);
	set_text(gear_value, gear_text(e->gear));
	fmt_value(buf, sizeof(buf), "%.0f", e->speed_kph);
	set_text(speed_value, buf);

	for (int i = 0; i < SETTINGS_TILE_COUNT; i++) {
		tile_update(&s_tiles[i], false);
	}
}


/* ------------------------------------------------------------------ COURSE, gauge style */

#define NEEDLE_COLOR HEX(0xFF5A36)
#define GAUGE_SCALE 1000 /* lv_scale works in integers: every dial runs 0..1000 internally */

typedef struct {
	lv_obj_t* holder;  /* d x d container, takes the long press */
	lv_obj_t* face;    /* baked image of the dial */
	lv_draw_buf_t* face_buf;
	bool dirty;        /* dial changed: re-bake before the next frame */
	lv_obj_t* scale;   /* the live lv_scale, hidden once baked */
	lv_obj_t* overlay; /* layer over the dial: needle, hub, texts */
	lv_obj_t* ring;    /* RPM dial only: shift-light rim */
	lv_obj_t* needle;
	lv_point_precise_t needle_pts[2];
	lv_obj_t* value_box;
	lv_obj_t* value;
	lv_obj_t* title;
	lv_scale_section_t* sec_lo;
	lv_scale_section_t* sec_hi;
	int diameter;
	int needle_len;
	int needle_tail;
	int32_t needle_cache;
	uint32_t box_cache, value_fg_cache, border_cache;
	uint8_t channel;
	float alarm_lo, alarm_hi;
	char labels[8][10];
	const char* label_ptrs[9];
} gauge_t;

#define SIDE_GAUGES 4
static gauge_t s_gauges[SIDE_GAUGES];
static gauge_t s_rpm_gauge;
static lv_obj_t *g_gear, *g_speed;
static int32_t s_rpm_gauge_max;
static lv_style_t st_red_major, st_red_minor;

/* Picks 4..7 major ticks so the step is a round number (1, 2, 2.5, 5 x 10^k). */
static int nice_major_count(float span) {
	for (int n = 7; n >= 4; n--) {
		const float step = span / (n - 1);
		const float mag = powf(10, floorf(log10f(step)));
		const float m = step / mag;
		if (fabsf(m - 1) < 1e-3f || fabsf(m - 2) < 1e-3f || fabsf(m - 2.5f) < 1e-3f || fabsf(m - 5) < 1e-3f) {
			return n;
		}
	}
	return 5;
}

static int32_t to_scale(const channel_t* c, float v) {
	const float f = (v - c->min) / (c->max - c->min);
	return (int32_t)(fminf(fmaxf(f, 0), 1) * GAUGE_SCALE);
}

static void gauge_create(gauge_t* g, lv_obj_t* parent, int d, bool big) {
	memset(g, 0, sizeof(*g));
	g->diameter = d;
	g->needle_cache = -1;

	g->holder = lv_obj_create(parent);
	lv_obj_set_size(g->holder, d, d);
	lv_obj_set_style_bg_opa(g->holder, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(g->holder, 0, 0);
	lv_obj_set_style_pad_all(g->holder, 0, 0);
	lv_obj_remove_flag(g->holder, LV_OBJ_FLAG_SCROLLABLE);

	g->face = lv_image_create(g->holder);
	lv_obj_set_pos(g->face, 0, 0);
	lv_obj_remove_flag(g->face, LV_OBJ_FLAG_CLICKABLE);

	g->scale = lv_scale_create(g->holder);
	lv_obj_set_pos(g->scale, 0, 0);
	lv_obj_remove_flag(g->scale, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_size(g->scale, d, d);
	lv_scale_set_mode(g->scale, LV_SCALE_MODE_ROUND_INNER);
	lv_scale_set_angle_range(g->scale, 270);
	lv_scale_set_rotation(g->scale, 135);
	lv_scale_set_range(g->scale, 0, GAUGE_SCALE);
	lv_scale_set_label_show(g->scale, true);

	lv_obj_set_style_bg_color(g->scale, C_TILE, 0);
	lv_obj_set_style_bg_opa(g->scale, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(g->scale, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_border_width(g->scale, big ? 2 : 1, 0);
	lv_obj_set_style_border_color(g->scale, C_SUBTLE, 0);
	lv_obj_set_style_pad_all(g->scale, d / 16, 0);
	lv_obj_set_style_arc_width(g->scale, 0, LV_PART_MAIN);
	lv_obj_remove_flag(g->scale, LV_OBJ_FLAG_SCROLLABLE);

	/* major ticks + labels */
	lv_obj_set_style_length(g->scale, d / 18, LV_PART_INDICATOR);
	lv_obj_set_style_line_width(g->scale, 2, LV_PART_INDICATOR);
	lv_obj_set_style_line_color(g->scale, C_TEXT, LV_PART_INDICATOR);
	lv_obj_set_style_text_color(g->scale, HEX(0xB4B2A9), LV_PART_INDICATOR);
	lv_obj_set_style_text_font(g->scale, big ? &lv_font_montserrat_16 : &lv_font_montserrat_14, LV_PART_INDICATOR);
	/* minor ticks */
	lv_obj_set_style_length(g->scale, d / 34, LV_PART_ITEMS);
	lv_obj_set_style_line_width(g->scale, 1, LV_PART_ITEMS);
	lv_obj_set_style_line_color(g->scale, C_SUBTLE, LV_PART_ITEMS);

	g->sec_lo = lv_scale_add_section(g->scale);
	lv_scale_section_set_style(g->sec_lo, LV_PART_INDICATOR, &st_red_major);
	lv_scale_section_set_style(g->sec_lo, LV_PART_ITEMS, &st_red_minor);
	g->sec_hi = lv_scale_add_section(g->scale);
	lv_scale_section_set_style(g->sec_hi, LV_PART_INDICATOR, &st_red_major);
	lv_scale_section_set_style(g->sec_hi, LV_PART_ITEMS, &st_red_minor);

	/*
	 * lv_scale positions a line needle relative to the scale's padded content area, which put
	 * the needle off-centre. The needle is drawn by hand on an overlay with no padding,
	 * placed exactly over the dial.
	 */
	const int pad = d / 16;
	g->overlay = lv_obj_create(g->holder);
	lv_obj_set_size(g->overlay, d, d);
	lv_obj_set_pos(g->overlay, 0, 0);
	lv_obj_set_style_bg_opa(g->overlay, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(g->overlay, 0, 0);
	lv_obj_set_style_pad_all(g->overlay, 0, 0);
	lv_obj_remove_flag(g->overlay, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(g->overlay, LV_OBJ_FLAG_SCROLLABLE);

	g->title = label(g->overlay, big ? &lv_font_montserrat_16 : &lv_font_montserrat_14, C_DIM, "");
	lv_obj_align(g->title, LV_ALIGN_CENTER, 0, big ? -d / 5 : d / 6);

	g->value_box = box(g->overlay, C_BG, 8);
	lv_obj_set_size(g->value_box, big ? 120 : d * 5 / 9, big ? 34 : 28);
	lv_obj_align(g->value_box, LV_ALIGN_BOTTOM_MID, 0, -d / 10);
	g->value = label(g->value_box, big ? &lv_font_montserrat_20 : &lv_font_montserrat_16, C_TEXT, "--");
	lv_obj_center(g->value);

	g->needle = lv_line_create(g->overlay);
	lv_obj_set_pos(g->needle, 0, 0);
	lv_obj_set_style_line_width(g->needle, big ? 4 : 3, 0);
	lv_obj_set_style_line_color(g->needle, NEEDLE_COLOR, 0);
	lv_obj_set_style_line_rounded(g->needle, true, 0);
	g->needle_len = d / 2 - pad - (big ? 14 : 10);
	g->needle_tail = big ? 16 : 10;

	lv_obj_t* hub = box(g->overlay, HEX(0x2C2C2A), LV_RADIUS_CIRCLE);
	lv_obj_set_size(hub, big ? 16 : 10, big ? 16 : 10);
	lv_obj_set_style_border_width(hub, 2, 0);
	lv_obj_set_style_border_color(hub, NEEDLE_COLOR, 0);
	lv_obj_remove_flag(hub, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_center(hub);

	if (big) {
		g->ring = lv_obj_create(g->overlay);
		lv_obj_set_size(g->ring, d, d);
		lv_obj_set_pos(g->ring, 0, 0);
		lv_obj_set_style_bg_opa(g->ring, LV_OPA_TRANSP, 0);
		lv_obj_set_style_radius(g->ring, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_border_width(g->ring, 4, 0);
		lv_obj_set_style_border_color(g->ring, C_RPM_SHIFT, 0);
		lv_obj_remove_flag(g->ring, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_flag(g->ring, LV_OBJ_FLAG_HIDDEN);
	}
	g->dirty = true;
}

/*
 * Renders the static dial (rim, ticks, labels, red zone) once into an RGB565 image. Without this
 * every needle move made LVGL redraw all ticks and labels under it (135 ms per frame measured
 * on the Guition, 2026-12-01). Must run while the dial is on screen.
 */
static void gauge_bake(gauge_t* g) {
	g->dirty = false;
	lv_obj_remove_flag(g->scale, LV_OBJ_FLAG_HIDDEN);
	lv_obj_update_layout(g->scale);
	lv_draw_buf_t* buf = lv_snapshot_take(g->scale, LV_COLOR_FORMAT_RGB565);
	if (!buf) {
		return; /* out of memory: keep drawing the live scale */
	}
	lv_image_set_src(g->face, buf);
	if (g->face_buf) {
		lv_draw_buf_destroy(g->face_buf);
	}
	g->face_buf = buf;
	lv_obj_add_flag(g->scale, LV_OBJ_FLAG_HIDDEN);
}

static void gauge_set_labels(gauge_t* g, int majors, float min, float max, const char* fmt, float divide) {
	if (majors > 8) {
		majors = 8;
	}
	for (int i = 0; i < majors; i++) {
		const float v = (min + (max - min) * i / (majors - 1)) / divide;
		snprintf(g->labels[i], sizeof(g->labels[i]), fmt, (double)v);
		g->label_ptrs[i] = g->labels[i];
	}
	g->label_ptrs[majors] = NULL;
	lv_scale_set_total_tick_count(g->scale, (majors - 1) * 4 + 1);
	lv_scale_set_major_tick_every(g->scale, 4);
	lv_scale_set_text_src(g->scale, g->label_ptrs);
}

static void gauge_bind(gauge_t* g, uint8_t channel, float alarm_lo, float alarm_hi) {
	const channel_t* c = channel_get(channel);
	g->channel = channel;
	g->alarm_lo = alarm_lo;
	g->alarm_hi = alarm_hi;
	g->needle_cache = -1;

	const float span = c->max - c->min;
	const int majors = nice_major_count(span);
	const float step = span / (majors - 1);
	gauge_set_labels(g, majors, c->min, c->max, step >= 1 ? "%.0f" : (step >= 0.1f ? "%.1f" : "%.2f"), 1);

	if (isnan(alarm_lo)) {
		lv_scale_section_set_range(g->sec_lo, GAUGE_SCALE + 1, GAUGE_SCALE + 1);
	} else {
		lv_scale_section_set_range(g->sec_lo, 0, to_scale(c, alarm_lo));
	}
	if (isnan(alarm_hi)) {
		lv_scale_section_set_range(g->sec_hi, GAUGE_SCALE + 1, GAUGE_SCALE + 1);
	} else {
		lv_scale_section_set_range(g->sec_hi, to_scale(c, alarm_hi), GAUGE_SCALE);
	}

	char title[32];
	snprintf(title, sizeof(title), c->unit[0] ? "%s %s" : "%s", c->name, c->unit);
	lv_label_set_text(g->title, title);
	lv_obj_set_style_text_color(g->title, HEX(CAT[c->cat].title), 0);
	lv_obj_set_style_border_color(g->scale, HEX(CAT[c->cat].border), 0);
	g->border_cache = lv_color_to_u32(HEX(CAT[c->cat].border));
	g->dirty = true;
}

static void gauge_needle(gauge_t* g, int32_t v) {
	v = (v / 2) * 2; /* 0.2 % steps */
	if (v == g->needle_cache) {
		return;
	}
	g->needle_cache = v;
	/* Same geometry as the scale: 270 degrees starting at 135 (bottom left), clockwise. */
	const float a = (135.0f + 270.0f * v / GAUGE_SCALE) * (float)M_PI / 180.0f;
	const float c = g->diameter / 2.0f;
	const float ca = cosf(a), sa = sinf(a);
	g->needle_pts[0].x = (lv_value_precise_t)(c - ca * g->needle_tail);
	g->needle_pts[0].y = (lv_value_precise_t)(c - sa * g->needle_tail);
	g->needle_pts[1].x = (lv_value_precise_t)(c + ca * g->needle_len);
	g->needle_pts[1].y = (lv_value_precise_t)(c + sa * g->needle_len);
	lv_line_set_points(g->needle, g->needle_pts, 2);
}

static void gauge_update_needle(gauge_t* g) {
	const channel_t* c = channel_get(g->channel);
	const float v = c->get(&s_snap.ecu);
	gauge_needle(g, isnan(v) ? 0 : to_scale(c, v));
}

static void gauge_update_text(gauge_t* g) {
	const channel_t* c = channel_get(g->channel);
	const float v = c->get(&s_snap.ecu);

	char buf[24];
	fmt_value(buf, sizeof(buf), c->fmt, v);
	set_text(g->value, buf);

	tile_t probe = { .channel = g->channel, .alarm_lo = g->alarm_lo, .alarm_hi = g->alarm_hi };
	const bool alarm = tile_alarm(&probe, v);
	const bool flash = alarm && FLASH_SLOW;
	set_bg(g->value_box, &g->box_cache, alarm && !flash ? C_ALARM_BG : HEX(0x0B0D10), 0);
	set_fg(g->value, &g->value_fg_cache, isnan(v) || !s_snap.ecu_link_ok ? C_SUBTLE : (alarm ? C_ALARM_FG : C_TEXT));
}

static void gauge_long_press_cb(lv_event_t* e) {
	open_editor((int)(uintptr_t)lv_event_get_user_data(e));
}

static void create_gauges(lv_obj_t* root) {
	lv_style_init(&st_red_major);
	lv_style_set_line_color(&st_red_major, C_ALARM_BORDER);
	lv_style_set_text_color(&st_red_major, C_ALARM_BORDER);
	lv_style_init(&st_red_minor);
	lv_style_set_line_color(&st_red_minor, HEX(0xA32D2D));

	const int big_d = PAGE_H - 16;
	const int side_d = (PAGE_H - 3 * PAD) / 2;
	const int side_x = (BOARD_LCD_H_RES - big_d) / 4;

	gauge_create(&s_rpm_gauge, root, big_d, true);
	lv_obj_align(s_rpm_gauge.holder, LV_ALIGN_CENTER, 0, 0);
	lv_label_set_text(s_rpm_gauge.title, "x1000 tr/min");
	lv_obj_set_style_text_color(s_rpm_gauge.title, HEX(0x85B7EB), 0);
	lv_obj_set_style_border_color(s_rpm_gauge.scale, HEX(0x185FA5), 0);
	s_rpm_gauge.border_cache = lv_color_to_u32(HEX(0x185FA5));

	g_gear = label(s_rpm_gauge.overlay, &lv_font_montserrat_48, C_TEXT, "N");
	lv_obj_move_to_index(s_rpm_gauge.ring, -1);
	lv_obj_align(g_gear, LV_ALIGN_CENTER, 0, big_d / 6);
	g_speed = s_rpm_gauge.value;
	lv_label_set_text(g_speed, "--- km/h");

	static const lv_align_t aligns[SIDE_GAUGES] = { LV_ALIGN_TOP_MID, LV_ALIGN_BOTTOM_MID, LV_ALIGN_TOP_MID, LV_ALIGN_BOTTOM_MID };
	for (int i = 0; i < SIDE_GAUGES; i++) {
		gauge_create(&s_gauges[i], root, side_d, false);
		const int x = (i < 2) ? -(BOARD_LCD_H_RES / 2 - side_x) : (BOARD_LCD_H_RES / 2 - side_x);
		lv_obj_align(s_gauges[i].holder, aligns[i], x, aligns[i] == LV_ALIGN_TOP_MID ? PAD / 2 : -PAD / 2);
		const tile_cfg_t* cfg = &settings()->tiles[i];
		gauge_bind(&s_gauges[i], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
		lv_obj_add_flag(s_gauges[i].holder, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_event_cb(s_gauges[i].holder, gauge_long_press_cb, LV_EVENT_LONG_PRESSED, (void*)(uintptr_t)i);
	}
}

static void update_gauges(bool slow) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const float limit = (isnan(e->rev_limit_rpm) || e->rev_limit_rpm < 1000) ? 8000 : e->rev_limit_rpm;
	int32_t max_k = (int32_t)ceilf(limit / 1000);
	if (max_k > 7 && (max_k & 1)) {
		max_k++; /* above 7 the dial is labelled 0, 2, 4 ...: keep the top label even */
	}

	/* Rebuild the RPM dial only when the limiter value changes. */
	if (max_k != s_rpm_gauge_max) {
		s_rpm_gauge_max = max_k;
		const int majors = max_k > 7 ? (int)(max_k / 2) + 1 : (int)max_k + 1;
		gauge_set_labels(&s_rpm_gauge, majors, 0, (float)max_k, "%.0f", 1);
		const int32_t red_from = (int32_t)((limit - 1000) / (max_k * 1000.0f) * GAUGE_SCALE);
		lv_scale_section_set_range(s_rpm_gauge.sec_hi, red_from, GAUGE_SCALE);
		lv_scale_section_set_range(s_rpm_gauge.sec_lo, GAUGE_SCALE + 1, GAUGE_SCALE + 1);
		s_rpm_gauge.dirty = true;
	}
	if (s_rpm_gauge.dirty) {
		gauge_bake(&s_rpm_gauge);
	}
	for (int i = 0; i < SIDE_GAUGES; i++) {
		if (s_gauges[i].dirty) {
			gauge_bake(&s_gauges[i]);
		}
	}

	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	gauge_needle(&s_rpm_gauge, (int32_t)(fminf(rpm / (max_k * 1000.0f), 1) * GAUGE_SCALE));

	for (int i = 0; i < SIDE_GAUGES; i++) {
		gauge_update_needle(&s_gauges[i]);
	}

	/* Shift light / cut: a red rim flashes over the dial. */
	static int8_t ring_shown = -1;
	const int8_t ring = (e->shift_light || e->cut_active) && FLASH_FAST;
	if (ring != ring_shown) {
		ring_shown = ring;
		if (ring) {
			lv_obj_remove_flag(s_rpm_gauge.ring, LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_add_flag(s_rpm_gauge.ring, LV_OBJ_FLAG_HIDDEN);
		}
	}

	if (!slow) {
		return;
	}
	set_text(g_gear, gear_text(e->gear));
	char buf[24];
	fmt_value(buf, sizeof(buf), "%.0f km/h", e->speed_kph);
	set_text(g_speed, buf);
	for (int i = 0; i < SIDE_GAUGES; i++) {
		gauge_update_text(&s_gauges[i]);
	}
}

static void apply_style(void) {
	if (settings()->style == DASH_STYLE_GAUGES) {
		lv_obj_add_flag(s_tiles_root, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(s_gauges_root, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(s_gauges_root, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(s_tiles_root, LV_OBJ_FLAG_HIDDEN);
	}
}

/* ------------------------------------------------------------------ tile editor (long press) */

static lv_obj_t* s_editor;
static int s_edit_tile;
static uint8_t s_edit_channel;
static float s_edit_lo, s_edit_hi;
static lv_obj_t *s_edit_name, *s_edit_lo_label, *s_edit_hi_label;

static void editor_refresh(void) {
	const channel_t* c = channel_get(s_edit_channel);
	char buf[48];
	snprintf(buf, sizeof(buf), "%s (%s)", c->name, c->unit[0] ? c->unit : "-");
	lv_label_set_text(s_edit_name, buf);
	lv_obj_set_style_text_color(s_edit_name, HEX(CAT[c->cat].title), 0);
	fmt_value(buf, sizeof(buf), c->fmt, s_edit_hi);
	lv_label_set_text(s_edit_hi_label, isnan(s_edit_hi) ? "off" : buf);
	fmt_value(buf, sizeof(buf), c->fmt, s_edit_lo);
	lv_label_set_text(s_edit_lo_label, isnan(s_edit_lo) ? "off" : buf);
}

static void editor_close(void) {
	if (s_editor) {
		lv_obj_delete(s_editor);
		s_editor = NULL;
	}
}

static void editor_pick_cb(lv_event_t* e) {
	s_edit_channel = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
	const channel_t* c = channel_get(s_edit_channel);
	s_edit_lo = c->alarm_lo;
	s_edit_hi = c->alarm_hi;
	editor_refresh();
}

/* user data: bit 0 = high (1) / low (0), bits 1-2 = 0 minus, 1 plus, 2 toggle off */
static void editor_adjust_cb(lv_event_t* e) {
	const uintptr_t code = (uintptr_t)lv_event_get_user_data(e);
	const bool high = code & 1;
	const int op = (int)(code >> 1);
	const channel_t* c = channel_get(s_edit_channel);
	float* v = high ? &s_edit_hi : &s_edit_lo;

	if (op == 2) {
		*v = isnan(*v) ? (c->min + c->max) / 2 : NAN;
	} else {
		if (isnan(*v)) {
			*v = (c->min + c->max) / 2;
		}
		*v += (op == 1 ? 1 : -1) * c->step;
	}
	editor_refresh();
}

static void editor_cancel_cb(lv_event_t* e) {
	(void)e;
	editor_close();
}

static void editor_ok_cb(lv_event_t* e) {
	(void)e;
	tile_cfg_t* cfg = &settings()->tiles[s_edit_tile];
	cfg->channel = s_edit_channel;
	cfg->alarm_lo = s_edit_lo;
	cfg->alarm_hi = s_edit_hi;
	settings_save(settings());
	tile_bind(&s_tiles[s_edit_tile], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
	if (s_edit_tile < SIDE_GAUGES) {
		gauge_bind(&s_gauges[s_edit_tile], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
	}
	editor_close();
}

static lv_obj_t* pill_button(lv_obj_t* parent, const char* text, int w, int h, lv_color_t bg) {
	lv_obj_t* b = lv_button_create(parent);
	lv_obj_set_size(b, w, h);
	lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(b, bg, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_t* l = label(b, &lv_font_montserrat_20, C_TEXT, text);
	lv_obj_center(l);
	return b;
}

static void editor_threshold_row(lv_obj_t* parent, const char* title, bool high, lv_obj_t** value_label) {
	lv_obj_t* r = row(parent, 330, 52, 8);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_t* t = label(r, &lv_font_montserrat_16, C_DIM, title);
	lv_obj_set_width(t, 60);
	lv_obj_t* minus = pill_button(r, "-", 52, 44, C_PILL);
	lv_obj_add_event_cb(minus, editor_adjust_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((0 << 1) | high));
	*value_label = label(r, &lv_font_montserrat_20, C_TEXT, "off");
	lv_obj_set_width(*value_label, 70);
	lv_obj_set_style_text_align(*value_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_t* plus = pill_button(r, "+", 52, 44, C_PILL);
	lv_obj_add_event_cb(plus, editor_adjust_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((1 << 1) | high));
	lv_obj_t* off = pill_button(r, "off", 52, 44, C_PILL);
	lv_obj_add_event_cb(off, editor_adjust_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((2 << 1) | high));
}

static void open_editor(int tile_index) {
	editor_close();
	s_edit_tile = tile_index;
	const tile_cfg_t* cfg = &settings()->tiles[tile_index];
	s_edit_channel = cfg->channel;
	s_edit_lo = cfg->alarm_lo;
	s_edit_hi = cfg->alarm_hi;

	s_editor = box(lv_layer_top(), HEX(0x000000), 0);
	lv_obj_set_size(s_editor, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
	lv_obj_set_style_bg_opa(s_editor, LV_OPA_70, 0);
	lv_obj_add_flag(s_editor, LV_OBJ_FLAG_CLICKABLE); /* swallow touches behind the panel */

	lv_obj_t* panel = box(s_editor, C_TILE, 20);
	lv_obj_set_size(panel, BOARD_LCD_H_RES - 40, BOARD_LCD_V_RES - 40);
	lv_obj_center(panel);
	lv_obj_set_style_pad_all(panel, 16, 0);

	/* Channel list, coloured by category */
	lv_obj_t* list = lv_list_create(panel);
	lv_obj_set_size(list, 360, BOARD_LCD_V_RES - 40 - 32);
	lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_set_style_bg_color(list, C_BG, 0);
	lv_obj_set_style_border_width(list, 0, 0);
	lv_obj_set_style_radius(list, 14, 0);
	for (uint8_t id = 0; id < CH_COUNT; id++) {
		const channel_t* c = channel_get(id);
		lv_obj_t* b = lv_list_add_button(list, NULL, c->name);
		lv_obj_set_style_bg_color(b, C_BG, 0);
		lv_obj_set_style_bg_color(b, HEX(0x2C2C2A), LV_STATE_PRESSED);
		lv_obj_set_style_text_color(b, HEX(CAT[c->cat].title), 0);
		lv_obj_set_style_text_font(b, &lv_font_montserrat_20, 0);
		lv_obj_set_style_border_width(b, 0, 0);
		lv_obj_add_event_cb(b, editor_pick_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)id);
	}

	/* Right column */
	lv_obj_t* right = lv_obj_create(panel);
	lv_obj_set_size(right, 340, BOARD_LCD_V_RES - 40 - 32);
	lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
	lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(right, 0, 0);
	lv_obj_set_style_pad_all(right, 0, 0);
	lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(right, 12, 0);
	lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

	char title[24];
	snprintf(title, sizeof(title), "Tuile %d", tile_index + 1);
	label(right, &lv_font_montserrat_16, C_DIM, title);
	s_edit_name = label(right, &lv_font_montserrat_28, C_TEXT, "");
	label(right, &lv_font_montserrat_16, C_DIM, "Alarmes");
	editor_threshold_row(right, "haute", true, &s_edit_hi_label);
	editor_threshold_row(right, "basse", false, &s_edit_lo_label);

	lv_obj_t* actions = row(right, 330, 60, 12);
	lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
	lv_obj_t* cancel = pill_button(actions, "Annuler", 150, 56, C_PILL);
	lv_obj_add_event_cb(cancel, editor_cancel_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t* ok = pill_button(actions, "Valider", 150, 56, HEX(0x0F6E56));
	lv_obj_add_event_cb(ok, editor_ok_cb, LV_EVENT_CLICKED, NULL);

	editor_refresh();
}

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

static void reset_tiles_cb(lv_event_t* e) {
	(void)e;
	const bool demo = settings()->demo;
	const uint8_t style = settings()->style;
	settings_defaults(settings());
	settings()->demo = demo;
	settings()->style = style;
	settings_save(settings());
	for (int i = 0; i < SETTINGS_TILE_COUNT; i++) {
		const tile_cfg_t* cfg = &settings()->tiles[i];
		tile_bind(&s_tiles[i], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
		if (i < SIDE_GAUGES) {
			gauge_bind(&s_gauges[i], cfg->channel, cfg->alarm_lo, cfg->alarm_hi);
		}
	}
}

static lv_obj_t* s_style_label;

static void style_label_refresh(void) {
	lv_label_set_text(s_style_label, settings()->style == DASH_STYLE_GAUGES ? "Style : Aiguilles" : "Style : Tuiles");
}

static void style_cb(lv_event_t* e) {
	(void)e;
	settings()->style = settings()->style == DASH_STYLE_GAUGES ? DASH_STYLE_TILES : DASH_STYLE_GAUGES;
	settings_save(settings());
	style_label_refresh();
	apply_style();
}

static void create_diag(lv_obj_t* page) {
	lv_obj_t* card = box(page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(card, 500, PAGE_H - 2 * PAD);
	lv_obj_align(card, LV_ALIGN_TOP_LEFT, PAD, 4);
	lv_obj_set_style_pad_all(card, 14, 0);
	diag_label = label(card, &lv_font_montserrat_16, C_TEXT, "");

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

	lv_obj_t* style_btn = pill_button(side, "Style", 230, 52, HEX(0x185FA5));
	s_style_label = lv_obj_get_child(style_btn, 0);
	style_label_refresh();
	lv_obj_add_event_cb(style_btn, style_cb, LV_EVENT_CLICKED, NULL);

	label(side, &lv_font_montserrat_14, C_DIM, "Appui long sur une tuile ou\nun cadran pour le changer");
	lv_obj_t* reset = pill_button(side, "Tuiles par defaut", 230, 52, C_PILL);
	lv_obj_add_event_cb(reset, reset_tiles_cb, LV_EVENT_CLICKED, NULL);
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

/* ------------------------------------------------------------------ bottom button bar */

typedef struct {
	lv_obj_t* btn;
	uint8_t bit;
	uint32_t on_bg, on_fg;
	uint32_t ring_cache;
} toggle_t;

enum { T_LAUNCH, T_ALS, T_TC, T_MAP2, T_COUNT };
static toggle_t s_toggles[T_COUNT];
static lv_obj_t* s_tc_preset_label;

static void toggle_cb(lv_event_t* e) {
	toggle_t* t = (toggle_t*)lv_event_get_user_data(e);
	dash_state_set_latched(t->bit, lv_obj_has_state(t->btn, LV_STATE_CHECKED));
}

static void tc_preset_cb(lv_event_t* e) {
	(void)e;
	static uint8_t preset = 0;
	preset = (preset % 4) + 1;
	dash_state_set_tc_preset(preset);
	char buf[8];
	snprintf(buf, sizeof(buf), "TC P%u", preset);
	lv_label_set_text(s_tc_preset_label, buf);
}

static lv_obj_t* bar_button(lv_obj_t* parent, const char* text) {
	lv_obj_t* b = pill_button(parent, text, 120, 52, C_PILL);
	lv_obj_set_style_border_width(b, 3, 0);
	lv_obj_set_style_border_color(b, C_PILL, 0);
	return b;
}

static void create_button_bar(lv_obj_t* scr) {
	lv_obj_t* bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, BAR_H, 0);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	static const struct { const char* text; uint8_t bit; uint32_t bg, fg; } defs[T_COUNT] = {
		[T_LAUNCH] = { "LAUNCH", KLM_BTN_LAUNCH, 0x0C447C, 0xB5D4F4 },
		[T_ALS] = { "ALS", KLM_BTN_ALS, 0x712B13, 0xF5C4B3 },
		[T_TC] = { "TC", KLM_BTN_TC, 0x085041, 0x9FE1CB },
		[T_MAP2] = { "MAP 2", KLM_BTN_MAP2, 0x3C3489, 0xCECBF6 },
	};

	for (int i = 0; i < T_COUNT; i++) {
		if (i == T_MAP2) {
			lv_obj_t* p = bar_button(bar, "TC P-");
			s_tc_preset_label = lv_obj_get_child(p, 0);
			lv_obj_add_event_cb(p, tc_preset_cb, LV_EVENT_CLICKED, NULL);
		}
		toggle_t* t = &s_toggles[i];
		t->bit = defs[i].bit;
		t->on_bg = defs[i].bg;
		t->on_fg = defs[i].fg;
		t->btn = bar_button(bar, defs[i].text);
		lv_obj_add_flag(t->btn, LV_OBJ_FLAG_CHECKABLE);
		lv_obj_set_style_bg_color(t->btn, HEX(t->on_bg), LV_STATE_CHECKED);
		lv_obj_set_style_text_color(lv_obj_get_child(t->btn, 0), HEX(t->on_fg), LV_STATE_CHECKED);
		lv_obj_add_event_cb(t->btn, toggle_cb, LV_EVENT_VALUE_CHANGED, t);
	}

	lv_obj_t* pit = bar_button(bar, "PIT");
	lv_obj_set_style_bg_color(pit, HEX(0x633806), LV_STATE_PRESSED);
	add_hold(pit, KLM_BTN_PIT1);
}

/* Ring = ECU feedback: green when the ECU agrees, amber when commanded but not confirmed. */
static void update_button_bar(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const bool confirmed[T_COUNT] = {
		[T_LAUNCH] = e->launch_armed,
		[T_ALS] = e->als_switch,
		[T_TC] = e->tc_enabled,
		[T_MAP2] = e->table_switch,
	};
	const bool link = s_snap.ecu_link_ok && e->dash_link_ok;
	for (int i = 0; i < T_COUNT; i++) {
		const bool commanded = lv_obj_has_state(s_toggles[i].btn, LV_STATE_CHECKED);
		lv_color_t ring = C_PILL;
		if (commanded && link && confirmed[i]) {
			ring = C_OK_FG;
		} else if (commanded) {
			ring = C_WARN_FG;
		}
		set_border(s_toggles[i].btn, &s_toggles[i].ring_cache, ring);
	}
}

/* ------------------------------------------------------------------ refresh + build */

static void refresh_cb(lv_timer_t* t) {
	(void)t;
	s_tick++;
	s_now_ms = dash_now_ms();
	dash_state_snapshot(&s_snap, s_now_ms);

	/*
	 * Needles and the RPM bar move at 40 Hz. Digits, colours and the other pages refresh at
	 * 10 Hz: faster is unreadable and only costs rendering time.
	 */
	const bool slow = (s_tick % 4) == 0;
	const uint32_t page = lv_tabview_get_tab_active(s_tabview);

	if (page == PAGE_COURSE) {
		if (settings()->style == DASH_STYLE_GAUGES) {
			update_gauges(slow);
		} else {
			update_course(slow);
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
	create_button_bar(scr);
	apply_style();

	/* 40 Hz: the panel itself tops out near 39 Hz (16 MHz pixel clock, 820 x 500 total). */
	lv_timer_create(refresh_cb, 25, NULL);
}
