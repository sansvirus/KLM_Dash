/*
 * KLM Dash UI, 800x480, LVGL 9.
 *
 *  +-----------------------------------------------------------+
 *  | status bar: ECU link | DASH link | CEL | ALS | LAUNCH | bus |  32 px
 *  +-----------------------------------------------------------+
 *  | tabs: COURSE  ALS/LAUNCH  TEMP  EGT  CRUISE  DIAG          |
 *  |                                                           |  376 px
 *  +-----------------------------------------------------------+
 *  | LAUNCH | ALS | TC | TC P- | MAP 2 | PIT (hold)            |  72 px
 *  +-----------------------------------------------------------+
 *
 * Every value is NAN when the ECU reports it absent; its tile then shows "--" (COURSE) or is
 * hidden (TEMP, EGT). When the ECU fast frame is stale, everything greys out.
 */

#include "ui.h"

#include <math.h>
#include <stdio.h>

#include "board.h"
#include "dash_state.h"
#include "lvgl.h"

#define STATUS_H 32
#define BAR_H 72
#define TABS_H (BOARD_LCD_V_RES - STATUS_H - BAR_H)

#define COL_BG lv_color_hex(0x000000)
#define COL_PANEL lv_color_hex(0x161616)
#define COL_TEXT lv_color_hex(0xF0F0F0)
#define COL_DIM lv_color_hex(0x606060)
#define COL_OK lv_color_hex(0x20C040)
#define COL_WARN lv_color_hex(0xFF9000)
#define COL_ALARM lv_color_hex(0xE00000)
#define COL_INFO lv_color_hex(0x2080FF)

/* V1 alarm thresholds, hard-coded. */
#define ALARM_CLT_C 105.0f
#define ALARM_OIL_KPA 100.0f
#define ALARM_OIL_MIN_RPM 1500.0f
#define ALARM_VBATT_V 12.0f
#define ALARM_EGT_C 950.0f
#define RPM_BAR_DEFAULT_MAX 8000.0f

static dash_snapshot_t s_snap;

/* ---------------------------------------------------------------- helpers */

static lv_obj_t* make_label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
	lv_obj_t* l = lv_label_create(parent);
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, color, 0);
	lv_label_set_text(l, text);
	return l;
}

static void style_plain(lv_obj_t* o, lv_color_t bg) {
	lv_obj_set_style_bg_color(o, bg, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(o, 0, 0);
	lv_obj_set_style_radius(o, 6, 0);
	lv_obj_set_style_pad_all(o, 4, 0);
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

typedef struct {
	lv_obj_t* box;
	lv_obj_t* title;
	lv_obj_t* value;
} tile_t;

static tile_t make_tile(lv_obj_t* parent, const char* title, const lv_font_t* value_font) {
	tile_t t;
	t.box = lv_obj_create(parent);
	style_plain(t.box, COL_PANEL);
	lv_obj_set_flex_flow(t.box, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(t.box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	t.title = make_label(t.box, &lv_font_montserrat_14, COL_DIM, title);
	t.value = make_label(t.box, value_font, COL_TEXT, "--");
	return t;
}

static void tile_set(tile_t* t, float v, const char* fmt, bool alarm) {
	if (isnan(v)) {
		lv_label_set_text(t->value, "--");
		lv_obj_set_style_bg_color(t->box, COL_PANEL, 0);
		return;
	}
	char buf[24];
	snprintf(buf, sizeof(buf), fmt, (double)v);
	lv_label_set_text(t->value, buf);
	lv_obj_set_style_bg_color(t->box, alarm ? COL_ALARM : COL_PANEL, 0);
}

static void tile_hide_if_nan(tile_t* t, float v, const char* fmt, bool alarm) {
	if (isnan(v)) {
		lv_obj_add_flag(t->box, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_remove_flag(t->box, LV_OBJ_FLAG_HIDDEN);
		tile_set(t, v, fmt, alarm);
	}
}

static lv_obj_t* make_grid(lv_obj_t* parent, int w, int h) {
	lv_obj_t* g = lv_obj_create(parent);
	lv_obj_set_size(g, w, h);
	lv_obj_set_style_bg_opa(g, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(g, 0, 0);
	lv_obj_set_style_pad_all(g, 4, 0);
	lv_obj_set_style_pad_gap(g, 6, 0);
	lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE);
	return g;
}

static void set_indicator(lv_obj_t* l, bool on, lv_color_t on_color) {
	lv_obj_set_style_text_color(l, on ? on_color : COL_DIM, 0);
}

/* ---------------------------------------------------------------- status bar */

static lv_obj_t *st_ecu, *st_dash, *st_cel, *st_als, *st_launch, *st_cut, *st_bus;

static void create_status_bar(lv_obj_t* scr) {
	lv_obj_t* bar = lv_obj_create(scr);
	lv_obj_set_size(bar, BOARD_LCD_H_RES, STATUS_H);
	lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
	style_plain(bar, COL_PANEL);
	lv_obj_set_style_radius(bar, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	st_ecu = make_label(bar, &lv_font_montserrat_16, COL_DIM, "ECU");
	st_dash = make_label(bar, &lv_font_montserrat_16, COL_DIM, "DASH LINK");
	st_cel = make_label(bar, &lv_font_montserrat_16, COL_DIM, "CEL");
	st_cut = make_label(bar, &lv_font_montserrat_16, COL_DIM, "CUT");
	st_launch = make_label(bar, &lv_font_montserrat_16, COL_DIM, "LAUNCH");
	st_als = make_label(bar, &lv_font_montserrat_16, COL_DIM, "ALS");
	st_bus = make_label(bar, &lv_font_montserrat_16, COL_DIM, "CAN");
}

static void update_status_bar(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	set_indicator(st_ecu, s_snap.ecu_link_ok, COL_OK);
	if (!s_snap.ecu_link_ok) {
		lv_obj_set_style_text_color(st_ecu, COL_ALARM, 0);
	}
	set_indicator(st_dash, s_snap.ecu_link_ok && e->dash_link_ok, COL_OK);
	set_indicator(st_cel, e->check_engine, COL_WARN);
	set_indicator(st_cut, e->cut_active, COL_ALARM);
	set_indicator(st_launch, e->launch_active, COL_INFO);
	set_indicator(st_als, e->als_active, COL_INFO);
	lv_label_set_text(st_bus, s_snap.bus_off ? "CAN BUS-OFF" : "CAN");
	set_indicator(st_bus, !s_snap.bus_off, COL_OK);
	if (s_snap.bus_off) {
		lv_obj_set_style_text_color(st_bus, COL_ALARM, 0);
	}
}

/* ---------------------------------------------------------------- COURSE */

enum { C_LAMBDA1, C_LAMBDA2, C_OILP, C_CLT, C_MAP, C_VBATT, C_OILT, C_TIMING, C_TILE_COUNT };

static lv_obj_t *rpm_bar, *rpm_label, *gear_label, *speed_label;
static tile_t course_tiles[C_TILE_COUNT];

static void create_course(lv_obj_t* tab) {
	lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_style_pad_all(tab, 4, 0);

	rpm_bar = lv_bar_create(tab);
	lv_obj_set_size(rpm_bar, BOARD_LCD_H_RES - 16, 36);
	lv_obj_align(rpm_bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_bar_set_range(rpm_bar, 0, (int32_t)RPM_BAR_DEFAULT_MAX);
	lv_obj_set_style_bg_color(rpm_bar, COL_PANEL, LV_PART_MAIN);
	lv_obj_set_style_bg_color(rpm_bar, COL_OK, LV_PART_INDICATOR);
	lv_obj_set_style_radius(rpm_bar, 4, LV_PART_MAIN);
	lv_obj_set_style_radius(rpm_bar, 4, LV_PART_INDICATOR);

	rpm_label = make_label(tab, &lv_font_montserrat_28, COL_TEXT, "---- rpm");
	lv_obj_align(rpm_label, LV_ALIGN_TOP_LEFT, 8, 44);
	speed_label = make_label(tab, &lv_font_montserrat_28, COL_TEXT, "--- km/h");
	lv_obj_align(speed_label, LV_ALIGN_TOP_RIGHT, -8, 44);
	gear_label = make_label(tab, &lv_font_montserrat_48, COL_TEXT, "-");
	lv_obj_align(gear_label, LV_ALIGN_TOP_MID, 0, 40);

	lv_obj_t* grid = make_grid(tab, BOARD_LCD_H_RES - 8, 200);
	lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
	static const char* titles[C_TILE_COUNT] = { "LAMBDA 1", "LAMBDA 2", "OIL kPa", "CLT C", "MAP kPa", "VBATT", "OIL C", "TIMING" };
	for (int i = 0; i < C_TILE_COUNT; i++) {
		course_tiles[i] = make_tile(grid, titles[i], &lv_font_montserrat_28);
		lv_obj_set_size(course_tiles[i].box, 186, 90);
	}
}

static const char* gear_text(int8_t gear) {
	static char buf[4];
	if (gear < 0) return "R";
	if (gear == 0) return "N";
	snprintf(buf, sizeof(buf), "%d", gear);
	return buf;
}

static void update_course(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	const float max_rpm = (isnan(e->rev_limit_rpm) || e->rev_limit_rpm < 1000) ? RPM_BAR_DEFAULT_MAX : e->rev_limit_rpm;

	lv_bar_set_range(rpm_bar, 0, (int32_t)max_rpm);
	lv_bar_set_value(rpm_bar, (int32_t)rpm, LV_ANIM_OFF);
	lv_color_t bar_color = COL_OK;
	if (e->shift_light || e->cut_active) {
		bar_color = COL_ALARM;
	} else if (rpm > max_rpm - 1000) {
		bar_color = COL_WARN;
	}
	lv_obj_set_style_bg_color(rpm_bar, bar_color, LV_PART_INDICATOR);

	if (isnan(e->rpm)) {
		lv_label_set_text(rpm_label, "---- rpm");
	} else {
		lv_label_set_text_fmt(rpm_label, "%d rpm", (int)e->rpm);
	}
	if (isnan(e->speed_kph)) {
		lv_label_set_text(speed_label, "--- km/h");
	} else {
		lv_label_set_text_fmt(speed_label, "%d km/h", (int)lroundf(e->speed_kph));
	}
	lv_label_set_text(gear_label, gear_text(e->gear));

	const bool oil_alarm = !isnan(e->oil_press_kpa) && e->rpm > ALARM_OIL_MIN_RPM && e->oil_press_kpa < ALARM_OIL_KPA;
	tile_set(&course_tiles[C_LAMBDA1], e->lambda1, "%.3f", false);
	tile_set(&course_tiles[C_LAMBDA2], e->lambda2, "%.3f", false);
	tile_set(&course_tiles[C_OILP], e->oil_press_kpa, "%.0f", oil_alarm);
	tile_set(&course_tiles[C_CLT], e->temp_c[KLM_T_CLT], "%.0f", e->temp_c[KLM_T_CLT] > ALARM_CLT_C);
	tile_set(&course_tiles[C_MAP], e->map_kpa, "%.0f", false);
	tile_set(&course_tiles[C_VBATT], e->vbatt, "%.1f", e->vbatt < ALARM_VBATT_V);
	tile_set(&course_tiles[C_OILT], e->temp_c[KLM_T_OIL], "%.0f", false);
	tile_set(&course_tiles[C_TIMING], e->ign_timing_deg, "%.1f", false);
}

/* ---------------------------------------------------------------- ALS / LAUNCH */

static lv_obj_t *als_flags, *launch_flags;
static tile_t als_time, als_cut, als_timing, boost_target, tc_trim_tile;

static void create_als(lv_obj_t* tab) {
	lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);
	als_flags = make_label(tab, &lv_font_montserrat_20, COL_TEXT, "");
	lv_obj_align(als_flags, LV_ALIGN_TOP_LEFT, 8, 4);
	launch_flags = make_label(tab, &lv_font_montserrat_20, COL_TEXT, "");
	lv_obj_align(launch_flags, LV_ALIGN_TOP_LEFT, 8, 64);

	lv_obj_t* grid = make_grid(tab, BOARD_LCD_H_RES - 8, 130);
	lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
	als_time = make_tile(grid, "ALS TIME LEFT s", &lv_font_montserrat_28);
	als_cut = make_tile(grid, "ALS CUT %", &lv_font_montserrat_28);
	als_timing = make_tile(grid, "ALS TIMING", &lv_font_montserrat_28);
	boost_target = make_tile(grid, "BOOST TGT kPa", &lv_font_montserrat_28);
	tc_trim_tile = make_tile(grid, "TC TRIM %", &lv_font_montserrat_28);
	tile_t* all[] = { &als_time, &als_cut, &als_timing, &boost_target, &tc_trim_tile };
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
		lv_obj_set_size(all[i]->box, 148, 110);
	}
}

static const char* on_off(bool b) {
	return b ? "ON" : "off";
}

static void update_als(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	lv_label_set_text_fmt(als_flags, "ALS  tune %s   switch %s   active %s   armed idle %s   %s",
		on_off(e->als_enabled), on_off(e->als_switch), on_off(e->als_active), on_off(e->als_armed_idle),
		e->als_timed_out ? "TIMED OUT" : "");
	lv_label_set_text_fmt(launch_flags, "LAUNCH  armed %s   active %s      FLAT SHIFT %s      TC %s / %s",
		on_off(e->launch_armed), on_off(e->launch_active), on_off(e->flat_shift),
		e->tc_enabled ? "enabled" : "disabled", e->tc_active ? "INTERVENING" : "idle");
	tile_set(&als_time, e->als_time_left_s, "%.1f", false);
	tile_set(&als_cut, e->als_cut_pct, "%.0f", false);
	tile_set(&als_timing, e->als_timing_deg, "%.1f", false);
	tile_set(&boost_target, e->boost_target_kpa, "%.0f", false);
	tile_set(&tc_trim_tile, (float)e->tc_trim, "%.0f", false);
}

/* ---------------------------------------------------------------- TEMP */

static tile_t temp_tiles[KLM_TEMP_COUNT];

static void create_temps(lv_obj_t* tab) {
	static const char* names[KLM_TEMP_COUNT] = {
		"CLT", "IAT", "OIL", "FUEL", "AMBIENT", "AUX 1", "AUX 2", "COMPRESSOR", "GEARBOX", "ECU MCU"
	};
	lv_obj_t* grid = make_grid(tab, BOARD_LCD_H_RES - 8, TABS_H - 48);
	for (int i = 0; i < KLM_TEMP_COUNT; i++) {
		temp_tiles[i] = make_tile(grid, names[i], &lv_font_montserrat_28);
		lv_obj_set_size(temp_tiles[i].box, 148, 100);
	}
}

static void update_temps(void) {
	for (int i = 0; i < KLM_TEMP_COUNT; i++) {
		const float t = s_snap.ecu.temp_c[i];
		tile_hide_if_nan(&temp_tiles[i], t, "%.1f C", i == KLM_T_CLT && t > ALARM_CLT_C);
	}
}

/* ---------------------------------------------------------------- EGT */

static tile_t egt_tiles[KLM_EGT_COUNT];

static void create_egt(lv_obj_t* tab) {
	lv_obj_t* grid = make_grid(tab, BOARD_LCD_H_RES - 8, TABS_H - 48);
	for (int i = 0; i < KLM_EGT_COUNT; i++) {
		char name[8];
		snprintf(name, sizeof(name), "EGT %d", i + 1);
		egt_tiles[i] = make_tile(grid, name, &lv_font_montserrat_28);
		lv_obj_set_size(egt_tiles[i].box, 186, 130);
	}
}

static void update_egt(void) {
	for (int i = 0; i < KLM_EGT_COUNT; i++) {
		const float t = s_snap.ecu.egt_c[i];
		tile_hide_if_nan(&egt_tiles[i], t, "%.0f C", t > ALARM_EGT_C);
	}
}

/* ---------------------------------------------------------------- CRUISE */

static lv_obj_t* cruise_label;

static void pulse_cb(lv_event_t* ev) {
	const uint8_t bit = (uint8_t)(uintptr_t)lv_event_get_user_data(ev);
	dash_state_pulse(bit, dash_now_ms());
}

static void hold_cb(lv_event_t* ev) {
	const uint8_t bit = (uint8_t)(uintptr_t)lv_event_get_user_data(ev);
	const lv_event_code_t code = lv_event_get_code(ev);
	dash_state_set_held(bit, code == LV_EVENT_PRESSED);
}

static lv_obj_t* make_button(lv_obj_t* parent, const char* text, int w, int h) {
	lv_obj_t* b = lv_button_create(parent);
	lv_obj_set_size(b, w, h);
	lv_obj_set_style_bg_color(b, COL_PANEL, 0);
	lv_obj_set_style_bg_color(b, COL_INFO, LV_STATE_CHECKED);
	lv_obj_set_style_bg_color(b, COL_INFO, LV_STATE_PRESSED);
	lv_obj_set_style_border_width(b, 3, 0);
	lv_obj_set_style_border_color(b, COL_DIM, 0);
	lv_obj_t* l = make_label(b, &lv_font_montserrat_20, COL_TEXT, text);
	lv_obj_center(l);
	return b;
}

static void add_hold(lv_obj_t* b, uint8_t bit) {
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_PRESSED, (void*)(uintptr_t)bit);
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_RELEASED, (void*)(uintptr_t)bit);
	lv_obj_add_event_cb(b, hold_cb, LV_EVENT_PRESS_LOST, (void*)(uintptr_t)bit);
}

static void create_cruise(lv_obj_t* tab) {
	cruise_label = make_label(tab, &lv_font_montserrat_28, COL_TEXT, "CRUISE --");
	lv_obj_align(cruise_label, LV_ALIGN_TOP_LEFT, 8, 4);

	lv_obj_t* grid = make_grid(tab, BOARD_LCD_H_RES - 8, 220);
	lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
	static const struct { const char* text; uint8_t bit; } cruise[] = {
		{ "ON", KLM_BTN_CRUISE_ENABLE }, { "SET", KLM_BTN_CRUISE_SET }, { "RES", KLM_BTN_CRUISE_RESUME },
		{ "+", KLM_BTN_CRUISE_INC }, { "-", KLM_BTN_CRUISE_DEC }, { "OFF", KLM_BTN_CRUISE_OFF },
	};
	for (size_t i = 0; i < sizeof(cruise) / sizeof(cruise[0]); i++) {
		lv_obj_t* b = make_button(grid, cruise[i].text, 120, 90);
		lv_obj_add_event_cb(b, pulse_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)cruise[i].bit);
	}
	lv_obj_t* pit2 = make_button(grid, "PIT 2", 120, 90);
	add_hold(pit2, KLM_BTN_PIT2);
	lv_obj_t* pit3 = make_button(grid, "PIT 3", 120, 90);
	add_hold(pit3, KLM_BTN_PIT3);
}

static void update_cruise(void) {
	static const char* states[] = { "OFF", "ARMED", "ENGAGED", "SUSPENDED" };
	const klm_ecu_state_t* e = &s_snap.ecu;
	const char* st = e->cruise_state < 4 ? states[e->cruise_state] : "?";
	if (isnan(e->cruise_target_kph)) {
		lv_label_set_text_fmt(cruise_label, "CRUISE %s", st);
	} else {
		lv_label_set_text_fmt(cruise_label, "CRUISE %s   target %d km/h   PIT %s (level %d)", st,
			(int)lroundf(e->cruise_target_kph), e->pit_limiter ? "ON" : "off", e->pit_level);
	}
}

/* ---------------------------------------------------------------- DIAG */

static lv_obj_t* diag_label;

static void create_diag(lv_obj_t* tab) {
	diag_label = make_label(tab, &lv_font_montserrat_16, COL_TEXT, "");
	lv_obj_align(diag_label, LV_ALIGN_TOP_LEFT, 8, 4);
}

static void update_diag(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	char dtc[96] = "";
	size_t n = 0;
	for (int i = 0; i < KLM_DTC_MAX && n < sizeof(dtc) - 8; i++) {
		if (e->dtc[i] != 0) {
			n += snprintf(dtc + n, sizeof(dtc) - n, "%u ", e->dtc[i]);
		}
	}
	const bool proto_ok = e->proto_major == KLM_PROTOCOL_MAJOR;
	static char text[512];
	snprintf(text, sizeof(text),
		"ECU protocol %u.%u %s   firmware %lu   uptime %u s\n"
		"Active codes (%u): %s\n"
		"Fuel cut code %u   spark cut code %u\n"
		"RX good %lu   CRC errors %lu   counter errors %lu\n"
		"TX %lu   TX errors %lu   %s\n"
		"Fans %s/%s   pump %s   DFCO %s   map 2 %s\n"
		"Ethanol %.1f %%   fuel level %.1f %%   rev limit %.0f rpm",
		e->proto_major, e->proto_minor, e->seen[KLM_IDENT] ? (proto_ok ? "OK" : "MISMATCH") : "(waiting)",
		(unsigned long)e->fw_version, e->uptime_s,
		e->dtc_count, n ? dtc : "none",
		e->fuel_cut_code, e->spark_cut_code,
		(unsigned long)e->rx_good, (unsigned long)e->rx_crc_errors, (unsigned long)e->rx_counter_errors,
		(unsigned long)s_snap.tx_count, (unsigned long)s_snap.tx_errors, s_snap.bus_off ? "BUS-OFF" : "",
		on_off(e->fan1), on_off(e->fan2), on_off(e->fuel_pump), on_off(e->dfco), on_off(e->table_switch),
		(double)e->ethanol_pct, (double)e->fuel_level_pct, (double)e->rev_limit_rpm);
	lv_label_set_text(diag_label, text);
}

/* ---------------------------------------------------------------- bottom button bar */

typedef struct {
	lv_obj_t* btn;
	uint8_t bit;
} toggle_t;

enum { T_LAUNCH, T_ALS, T_TC, T_MAP2, T_COUNT };
static toggle_t toggles[T_COUNT];
static lv_obj_t* tc_preset_btn;
static lv_obj_t* tc_preset_label;

static void toggle_cb(lv_event_t* ev) {
	toggle_t* t = (toggle_t*)lv_event_get_user_data(ev);
	dash_state_set_latched(t->bit, lv_obj_has_state(t->btn, LV_STATE_CHECKED));
}

static void tc_preset_cb(lv_event_t* ev) {
	(void)ev;
	static uint8_t preset = 0;
	preset = (preset % 4) + 1; /* 1 -> 2 -> 3 -> 4 -> 1 */
	dash_state_set_tc_preset(preset);
	lv_label_set_text_fmt(tc_preset_label, "TC P%u", preset);
}

static void create_button_bar(lv_obj_t* scr) {
	lv_obj_t* bar = make_grid(scr, BOARD_LCD_H_RES, BAR_H);
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	static const struct { const char* text; uint8_t bit; } defs[T_COUNT] = {
		[T_LAUNCH] = { "LAUNCH", KLM_BTN_LAUNCH },
		[T_ALS] = { "ALS", KLM_BTN_ALS },
		[T_TC] = { "TC", KLM_BTN_TC },
		[T_MAP2] = { "MAP 2", KLM_BTN_MAP2 },
	};

	for (int i = 0; i < T_COUNT; i++) {
		if (i == T_MAP2) {
			tc_preset_btn = make_button(bar, "TC P-", 120, 60);
			tc_preset_label = lv_obj_get_child(tc_preset_btn, 0);
			lv_obj_add_event_cb(tc_preset_btn, tc_preset_cb, LV_EVENT_CLICKED, NULL);
		}
		toggles[i].bit = defs[i].bit;
		toggles[i].btn = make_button(bar, defs[i].text, 120, 60);
		lv_obj_add_flag(toggles[i].btn, LV_OBJ_FLAG_CHECKABLE);
		lv_obj_add_event_cb(toggles[i].btn, toggle_cb, LV_EVENT_VALUE_CHANGED, &toggles[i]);
	}

	lv_obj_t* pit = make_button(bar, "PIT", 120, 60);
	add_hold(pit, KLM_BTN_PIT1);
}

/*
 * Border = what the ECU reports: green when it agrees with the button, orange when we command
 * ON but the ECU does not show it (input not assigned in the tune, link down, ...).
 */
static void update_button_bar(void) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const bool confirmed[T_COUNT] = {
		[T_LAUNCH] = e->launch_armed,
		[T_ALS] = e->als_switch,
		[T_TC] = e->tc_enabled,
		[T_MAP2] = e->table_switch,
	};
	for (int i = 0; i < T_COUNT; i++) {
		const bool commanded = lv_obj_has_state(toggles[i].btn, LV_STATE_CHECKED);
		lv_color_t c = COL_DIM;
		if (s_snap.ecu_link_ok && e->dash_link_ok && commanded == confirmed[i]) {
			c = commanded ? COL_OK : COL_DIM;
		} else if (commanded) {
			c = COL_WARN;
		}
		lv_obj_set_style_border_color(toggles[i].btn, c, 0);
	}
}

/* ---------------------------------------------------------------- refresh */

static void refresh_cb(lv_timer_t* t) {
	(void)t;
	dash_state_snapshot(&s_snap, dash_now_ms());
	update_status_bar();
	update_course();
	update_als();
	update_temps();
	update_egt();
	update_cruise();
	update_diag();
	update_button_bar();
}

void ui_create(void) {
	lv_obj_t* scr = lv_screen_active();
	lv_obj_set_style_bg_color(scr, COL_BG, 0);
	lv_obj_set_style_text_color(scr, COL_TEXT, 0);
	lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

	create_status_bar(scr);

	lv_obj_t* tv = lv_tabview_create(scr);
	lv_obj_set_size(tv, BOARD_LCD_H_RES, TABS_H);
	lv_obj_align(tv, LV_ALIGN_TOP_MID, 0, STATUS_H);
	lv_tabview_set_tab_bar_position(tv, LV_DIR_TOP);
	lv_tabview_set_tab_bar_size(tv, 44);
	lv_obj_set_style_bg_color(tv, COL_BG, 0);
	lv_obj_set_style_text_font(lv_tabview_get_tab_bar(tv), &lv_font_montserrat_16, 0);

	create_course(lv_tabview_add_tab(tv, "COURSE"));
	create_als(lv_tabview_add_tab(tv, "ALS / LAUNCH"));
	create_temps(lv_tabview_add_tab(tv, "TEMP"));
	create_egt(lv_tabview_add_tab(tv, "EGT"));
	create_cruise(lv_tabview_add_tab(tv, "CRUISE"));
	create_diag(lv_tabview_add_tab(tv, "DIAG"));

	create_button_bar(scr);

	lv_timer_create(refresh_cb, 50, NULL);
}
