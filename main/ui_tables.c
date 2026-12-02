/*
 * TABLES page: view and edit the ECU's VE and ignition tables, watch and drive LTFT (autotune).
 * Protocol v1.1 table service, client in components/klm_protocol/klm_tune.c, glue in tune_link.c.
 *
 *  +--------------------------------------------------------------------------------+
 *  | [VE][AVANCE][LTFT]  [<][^][v][>]  [Suivre]   status line                       |
 *  |        rpm axis (10 columns)                       |  cell: rpm / load          |
 *  |  load  [cell][cell]...                             |  value                     |
 *  |  axis  8 rows, high load on top                    |  [-] [+]  Pas  Zone        |
 *  |        white border = engine, cyan = selected      |  [Sauver]  (or LTFT keys)  |
 *  +--------------------------------------------------------------------------------+
 *
 * Every edit is absolute (cached value + step) and bounded by the ECU (range, 10 % / 5 deg per
 * write). Nothing reaches flash before "Sauver", which asks for confirmation.
 */

#include "ui_tables.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dash_state.h"
#include "klm_tune.h"
#include "lvgl.h"
#include "tune_link.h"

#define W_COLS 10
#define W_ROWS 8
#define HEAD_H 44
#define AXIS_W 54
#define AXIS_H 22
#define CELL_W 56
#define CELL_H 33
#define PAD 8
#define SIDE_X (PAD + AXIS_W + W_COLS * CELL_W + 10)

#define HEX(x) lv_color_hex(x)
#define C_PILL HEX(0x1C1F24)
#define C_TILE HEX(0x16191E)
#define C_TEXT HEX(0xFFFFFF)
#define C_DIM HEX(0x888780)
#define C_WARN HEX(0xEF9F27)
#define C_ALARM HEX(0xF7C1C1)
#define C_SEL HEX(0x00C8FF)
#define C_ACTIVE HEX(0x185FA5)

static const char* TABLE_NAMES[KLM_TBL_COUNT] = { "VE", "AVANCE", "LTFT" };

/* ------------------------------------------------------------------ state */

typedef struct {
	lv_obj_t* obj;
	lv_obj_t* text;
	uint32_t bg, border, fg;
	char shown[10];
} cell_t;

static cell_t s_cells[W_ROWS][W_COLS];
static lv_obj_t* s_col_axis[W_COLS];
static lv_obj_t* s_row_axis[W_ROWS];
static lv_obj_t* s_table_btn[KLM_TBL_COUNT];
static lv_obj_t* s_follow_btn;
static lv_obj_t* s_status;
static lv_obj_t* s_sel_where;
static lv_obj_t* s_sel_value;
static lv_obj_t* s_edit_box;
static lv_obj_t* s_ltft_box;
static lv_obj_t* s_step_label;
static lv_obj_t* s_zone_btn;
static lv_obj_t* s_learn_btn;
static lv_obj_t* s_correct_btn;
static lv_obj_t* s_apply_btn;
static lv_obj_t* s_modal;
static void (*s_modal_cb)(void);

static uint8_t s_table = KLM_TBL_VE;
static int s_r0, s_c0;          /* window origin: lowest row, first column */
static int s_sel_r = -1, s_sel_c = -1;
static bool s_follow = true;
static bool s_zone;
static uint8_t s_step_idx = 1;
static uint32_t s_seen_result;
static uint32_t s_last_ltft_refresh;
static dash_snapshot_t s_snap_copy;

static const float STEPS_VE[4] = { 0.1f, 0.5f, 1.0f, 2.0f };
static const float STEPS_IGN[4] = { 0.25f, 0.5f, 1.0f, 2.0f };

/* ------------------------------------------------------------------ helpers */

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

static lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
	lv_obj_t* l = lv_label_create(parent);
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, color, 0);
	lv_label_set_text(l, text);
	return l;
}

static lv_obj_t* button(lv_obj_t* parent, const char* text, int w, int h, lv_color_t bg, lv_event_cb_t cb, void* ud) {
	lv_obj_t* b = lv_button_create(parent);
	lv_obj_set_size(b, w, h);
	lv_obj_set_style_radius(b, h / 2, 0);
	lv_obj_set_style_bg_color(b, bg, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_t* l = label(b, &lv_font_montserrat_16, C_TEXT, text);
	lv_obj_center(l);
	if (cb) {
		lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
	}
	return b;
}

static void set_text(lv_obj_t* l, const char* text) {
	if (strcmp(lv_label_get_text(l), text) != 0) {
		lv_label_set_text(l, text);
	}
}

static void set_btn_on(lv_obj_t* b, bool on, lv_color_t on_color) {
	lv_obj_set_style_bg_color(b, on ? on_color : C_PILL, 0);
}

/* change-only variant for the 10 Hz refresh (a style write always re-renders) */
static void set_btn_on_cached(lv_obj_t* b, int8_t* cache, bool on, lv_color_t on_color) {
	if (*cache != (int8_t)on) {
		*cache = (int8_t)on;
		set_btn_on(b, on, on_color);
	}
}

static int clampi(int v, int lo, int hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}

static float step_value(void) {
	return s_table == KLM_TBL_IGN ? STEPS_IGN[s_step_idx] : STEPS_VE[s_step_idx];
}

/* Dark ramp so white digits stay readable: blue -> green -> amber -> red. */
static lv_color_t ramp(float t) {
	static const uint32_t stops[4] = { 0x1F3F6B, 0x1E6B3A, 0x7A6200, 0x7A2318 };
	t = t < 0 ? 0 : (t > 1 ? 1 : t);
	const float x = t * 3;
	int i = (int)x;
	if (i >= 3) i = 2;
	const float f = x - i;
	const uint32_t a = stops[i], b = stops[i + 1];
	const int r = (int)(((a >> 16) & 0xFF) * (1 - f) + ((b >> 16) & 0xFF) * f);
	const int g = (int)(((a >> 8) & 0xFF) * (1 - f) + ((b >> 8) & 0xFF) * f);
	const int bl = (int)((a & 0xFF) * (1 - f) + (b & 0xFF) * f);
	return lv_color_make(r, g, bl);
}

/* LTFT: grey near zero, red when the ECU adds fuel, blue when it removes. */
static lv_color_t ltft_color(int32_t raw) {
	const float m = fminf(fabsf(raw) / 1000.0f, 1.0f); /* full colour at 10 % */
	if (fabsf(raw) < 50) {
		return HEX(0x2C2C2A);
	}
	return raw > 0 ? lv_color_make(44 + (int)(110 * m), 28, 26) : lv_color_make(26, 40, 44 + (int)(110 * m));
}

/* ------------------------------------------------------------------ modal */

static void modal_close(void) {
	if (s_modal) {
		lv_obj_delete(s_modal);
		s_modal = NULL;
	}
}

static void modal_cancel_cb(lv_event_t* e) {
	(void)e;
	modal_close();
}

static void modal_ok_cb(lv_event_t* e) {
	(void)e;
	void (*cb)(void) = s_modal_cb;
	modal_close();
	if (cb) {
		cb();
	}
}

static void confirm(const char* text, const char* ok_text, void (*cb)(void)) {
	modal_close();
	s_modal_cb = cb;
	s_modal = lv_obj_create(lv_layer_top());
	lv_obj_set_size(s_modal, LV_PCT(100), LV_PCT(100));
	lv_obj_set_style_bg_color(s_modal, HEX(0x000000), 0);
	lv_obj_set_style_bg_opa(s_modal, LV_OPA_70, 0);
	lv_obj_set_style_border_width(s_modal, 0, 0);
	lv_obj_remove_flag(s_modal, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t* panel = box(s_modal, C_TILE, 18);
	lv_obj_set_size(panel, 520, 220);
	lv_obj_center(panel);
	lv_obj_t* l = label(panel, &lv_font_montserrat_20, C_TEXT, text);
	lv_obj_set_width(l, 480);
	lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
	lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 24);
	lv_obj_t* cancel = button(panel, "Annuler", 200, 56, C_PILL, modal_cancel_cb, NULL);
	lv_obj_align(cancel, LV_ALIGN_BOTTOM_LEFT, 30, -20);
	lv_obj_t* ok = button(panel, ok_text, 200, 56, HEX(0x0F6E56), modal_ok_cb, NULL);
	lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, -30, -20);
}

/* ------------------------------------------------------------------ actions */

static void select_table(uint8_t t) {
	s_table = t;
	s_sel_r = s_sel_c = -1;
	s_r0 = s_c0 = 0;
	s_step_idx = 1;
	for (int i = 0; i < KLM_TBL_COUNT; i++) {
		set_btn_on(s_table_btn[i], i == t, C_ACTIVE);
	}
	if (t == KLM_TBL_LTFT1) {
		lv_obj_add_flag(s_edit_box, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(s_ltft_box, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_remove_flag(s_edit_box, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(s_ltft_box, LV_OBJ_FLAG_HIDDEN);
	}
	char buf[24];
	snprintf(buf, sizeof(buf), "Pas %.2g %s", (double)step_value(), t == KLM_TBL_IGN ? "deg" : "%");
	lv_label_set_text(s_step_label, buf);
	klm_tune_t* c = tune_link_lock();
	tune_link_ensure(c, t);
	tune_link_unlock();
}

static void table_cb(lv_event_t* e) {
	select_table((uint8_t)(uintptr_t)lv_event_get_user_data(e));
}

static void move_cb(lv_event_t* e) {
	const int dir = (int)(uintptr_t)lv_event_get_user_data(e);
	klm_tune_t* c = tune_link_lock();
	const int rows = c->t[s_table].rows, cols = c->t[s_table].cols;
	tune_link_unlock();
	switch (dir) {
	case 0: s_c0 -= W_COLS / 2; break;
	case 1: s_r0 += W_ROWS / 2; break;
	case 2: s_r0 -= W_ROWS / 2; break;
	default: s_c0 += W_COLS / 2; break;
	}
	s_c0 = clampi(s_c0, 0, cols > W_COLS ? cols - W_COLS : 0);
	s_r0 = clampi(s_r0, 0, rows > W_ROWS ? rows - W_ROWS : 0);
	s_follow = false;
	set_btn_on(s_follow_btn, false, C_ACTIVE);
}

static void follow_cb(lv_event_t* e) {
	(void)e;
	s_follow = !s_follow;
	set_btn_on(s_follow_btn, s_follow, C_ACTIVE);
}

static void cell_cb(lv_event_t* e) {
	const int idx = (int)(uintptr_t)lv_event_get_user_data(e);
	const int k = idx / W_COLS, col = idx % W_COLS;
	s_sel_r = s_r0 + (W_ROWS - 1 - k);
	s_sel_c = s_c0 + col;
}

static void nudge(int sign) {
	if (s_sel_r < 0 || s_table == KLM_TBL_LTFT1) {
		return;
	}
	const int32_t delta = (int32_t)lroundf(step_value() * 100) * sign;
	const int32_t lo = s_table == KLM_TBL_IGN ? -9000 : 0;
	const int32_t hi = s_table == KLM_TBL_IGN ? 9000 : 65000;
	klm_tune_t* c = tune_link_lock();
	const klm_table_t* t = &c->t[s_table];
	if (klm_tune_table_ready(c, s_table) && t->writable) {
		const int span = s_zone ? 1 : 0;
		for (int r = s_sel_r - span; r <= s_sel_r + span; r++) {
			for (int col = s_sel_c - span; col <= s_sel_c + span; col++) {
				if (r < 0 || col < 0 || r >= t->rows || col >= t->cols) {
					continue;
				}
				int32_t v = t->cell[r][col] + delta;
				v = v < lo ? lo : (v > hi ? hi : v);
				klm_tune_write(c, s_table, (uint8_t)r, (uint8_t)col, v);
			}
		}
	}
	tune_link_unlock();
}

static void plus_cb(lv_event_t* e) {
	(void)e;
	nudge(+1);
}

static void minus_cb(lv_event_t* e) {
	(void)e;
	nudge(-1);
}

static void step_cb(lv_event_t* e) {
	(void)e;
	s_step_idx = (s_step_idx + 1) % 4;
	char buf[24];
	snprintf(buf, sizeof(buf), "Pas %.2g %s", (double)step_value(), s_table == KLM_TBL_IGN ? "deg" : "%");
	lv_label_set_text(s_step_label, buf);
}

static void zone_cb(lv_event_t* e) {
	(void)e;
	s_zone = !s_zone;
	set_btn_on(s_zone_btn, s_zone, C_ACTIVE);
	lv_label_set_text(lv_obj_get_child(s_zone_btn, 0), s_zone ? "Zone 3x3" : "Zone 1 case");
}

static void do_simple(uint8_t op, uint8_t bits) {
	klm_tune_t* c = tune_link_lock();
	klm_tune_simple(c, op, bits);
	tune_link_unlock();
}

static void do_burn(void) {
	do_simple(KLM_OP_BURN, 0);
}

static void burn_cb(lv_event_t* e) {
	(void)e;
	confirm("Sauvegarder la tune dans l'ECU ? L'ECU ecrit en flash des que c'est possible (moteur arrete).",
		"Sauvegarder", do_burn);
}

static uint8_t ltft_bits(void) {
	return (s_snap_copy.ecu.ltft_learn ? 1 : 0) | (s_snap_copy.ecu.ltft_correct ? 2 : 0);
}

static void learn_cb(lv_event_t* e) {
	(void)e;
	do_simple(KLM_OP_LTFT_MODE, ltft_bits() ^ 1);
}

static void correct_cb(lv_event_t* e) {
	(void)e;
	do_simple(KLM_OP_LTFT_MODE, ltft_bits() ^ 2);
}

static void do_apply(void) {
	do_simple(KLM_OP_LTFT_APPLY, 0);
}

static void apply_cb(lv_event_t* e) {
	(void)e;
	confirm("Reporter les corrections LTFT dans la VE puis les remettre a zero ? Moteur arrete depuis 10 s. "
		"Pense a Sauver ensuite.", "Appliquer", do_apply);
}

static void do_reset(void) {
	do_simple(KLM_OP_LTFT_RESET, 0);
}

static void reset_cb(lv_event_t* e) {
	(void)e;
	confirm("Remettre toutes les corrections LTFT a zero ? Moteur arrete depuis 10 s.", "Remettre a 0", do_reset);
}

/* ------------------------------------------------------------------ build */

void ui_tables_create(lv_obj_t* page, int page_h) {
	/* header */
	for (int i = 0; i < KLM_TBL_COUNT; i++) {
		s_table_btn[i] = button(page, TABLE_NAMES[i], 88, 40, C_PILL, table_cb, (void*)(uintptr_t)i);
		lv_obj_set_pos(s_table_btn[i], PAD + i * 92, 2);
	}
	static const char* arrows[4] = { LV_SYMBOL_LEFT, LV_SYMBOL_UP, LV_SYMBOL_DOWN, LV_SYMBOL_RIGHT };
	for (int i = 0; i < 4; i++) {
		lv_obj_t* b = button(page, arrows[i], 46, 40, C_PILL, move_cb, (void*)(uintptr_t)i);
		lv_obj_set_pos(b, PAD + 3 * 92 + 8 + i * 50, 2);
	}
	s_follow_btn = button(page, "Suivre", 92, 40, C_ACTIVE, follow_cb, NULL);
	lv_obj_set_pos(s_follow_btn, PAD + 3 * 92 + 8 + 4 * 50 + 8, 2);
	s_status = label(page, &lv_font_montserrat_14, C_DIM, "");
	lv_obj_set_width(s_status, 790 - (PAD + 3 * 92 + 8 + 4 * 50 + 8 + 100));
	lv_label_set_long_mode(s_status, LV_LABEL_LONG_DOT);
	lv_obj_set_pos(s_status, PAD + 3 * 92 + 8 + 4 * 50 + 8 + 100, 14);

	/* grid */
	const int gy = HEAD_H + 8;
	for (int i = 0; i < W_COLS; i++) {
		s_col_axis[i] = label(page, &lv_font_montserrat_14, C_DIM, "");
		lv_obj_set_width(s_col_axis[i], CELL_W);
		lv_obj_set_style_text_align(s_col_axis[i], LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_pos(s_col_axis[i], PAD + AXIS_W + i * CELL_W, gy);
	}
	for (int k = 0; k < W_ROWS; k++) {
		s_row_axis[k] = label(page, &lv_font_montserrat_14, C_DIM, "");
		lv_obj_set_width(s_row_axis[k], AXIS_W - 6);
		lv_obj_set_style_text_align(s_row_axis[k], LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_set_pos(s_row_axis[k], PAD, gy + AXIS_H + k * CELL_H + 8);
		for (int col = 0; col < W_COLS; col++) {
			cell_t* c = &s_cells[k][col];
			c->obj = box(page, HEX(0x2C2C2A), 4);
			lv_obj_set_size(c->obj, CELL_W - 2, CELL_H - 2);
			lv_obj_set_pos(c->obj, PAD + AXIS_W + col * CELL_W, gy + AXIS_H + k * CELL_H);
			lv_obj_set_style_border_width(c->obj, 2, 0);
			lv_obj_set_style_border_color(c->obj, HEX(0x2C2C2A), 0);
			lv_obj_add_flag(c->obj, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_add_event_cb(c->obj, cell_cb, LV_EVENT_PRESSED, (void*)(uintptr_t)(k * W_COLS + col));
			c->text = label(c->obj, &lv_font_montserrat_14, C_TEXT, "");
			lv_obj_center(c->text);
		}
	}

	/* side panel */
	lv_obj_t* side = box(page, C_TILE, 14);
	const int side_w = 800 - SIDE_X - PAD;
	lv_obj_set_size(side, side_w, page_h - gy - 6);
	lv_obj_set_pos(side, SIDE_X, gy);
	lv_obj_set_style_pad_all(side, 8, 0);

	s_sel_where = label(side, &lv_font_montserrat_14, C_DIM, "Touche une case");
	lv_obj_set_pos(s_sel_where, 0, 0);
	s_sel_value = label(side, &lv_font_montserrat_28, C_TEXT, "--");
	lv_obj_set_pos(s_sel_value, 0, 20);

	const int inner = side_w - 16;
	s_edit_box = lv_obj_create(side);
	lv_obj_set_size(s_edit_box, inner, 200);
	lv_obj_set_pos(s_edit_box, 0, 60);
	lv_obj_set_style_bg_opa(s_edit_box, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(s_edit_box, 0, 0);
	lv_obj_set_style_pad_all(s_edit_box, 0, 0);
	lv_obj_remove_flag(s_edit_box, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t* minus = button(s_edit_box, "-", inner / 2 - 3, 52, HEX(0x042C53), minus_cb, NULL);
	lv_obj_set_pos(minus, 0, 0);
	lv_obj_t* plus = button(s_edit_box, "+", inner / 2 - 3, 52, HEX(0x042C53), plus_cb, NULL);
	lv_obj_set_pos(plus, inner / 2 + 3, 0);
	lv_obj_t* step = button(s_edit_box, "", inner, 40, C_PILL, step_cb, NULL);
	lv_obj_set_pos(step, 0, 58);
	s_step_label = lv_obj_get_child(step, 0);
	s_zone_btn = button(s_edit_box, "Zone 1 case", inner, 40, C_PILL, zone_cb, NULL);
	lv_obj_set_pos(s_zone_btn, 0, 104);
	lv_obj_t* burn = button(s_edit_box, "Sauver", inner, 44, HEX(0x0F6E56), burn_cb, NULL);
	lv_obj_set_pos(burn, 0, 150);

	s_ltft_box = lv_obj_create(side);
	lv_obj_set_size(s_ltft_box, inner, 200);
	lv_obj_set_pos(s_ltft_box, 0, 60);
	lv_obj_set_style_bg_opa(s_ltft_box, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(s_ltft_box, 0, 0);
	lv_obj_set_style_pad_all(s_ltft_box, 0, 0);
	lv_obj_remove_flag(s_ltft_box, LV_OBJ_FLAG_SCROLLABLE);
	s_learn_btn = button(s_ltft_box, "Apprendre", inner, 40, C_PILL, learn_cb, NULL);
	lv_obj_set_pos(s_learn_btn, 0, 0);
	s_correct_btn = button(s_ltft_box, "Corriger", inner, 40, C_PILL, correct_cb, NULL);
	lv_obj_set_pos(s_correct_btn, 0, 46);
	s_apply_btn = button(s_ltft_box, "Appliquer a la VE", inner, 44, HEX(0x0F6E56), apply_cb, NULL);
	lv_obj_set_pos(s_apply_btn, 0, 98);
	lv_obj_t* reset = button(s_ltft_box, "Remettre a 0", inner, 40, C_PILL, reset_cb, NULL);
	lv_obj_set_pos(reset, 0, 150);

	select_table(KLM_TBL_VE);
}

/* ------------------------------------------------------------------ refresh (10 Hz) */

typedef struct {
	bool ready;
	uint8_t loaded, rows, cols;
	bool writable;
	uint16_t axis[2][KLM_TUNE_MAX_DIM];
	int32_t win[W_ROWS][W_COLS];
	uint32_t pend[W_ROWS];
	int32_t vmin, vmax;
	int32_t sel;
	uint8_t last_op, last_status;
	uint32_t last_ms, result_counter;
} view_t;

static void fmt_cell(char* buf, size_t n, int32_t raw) {
	if (s_table == KLM_TBL_LTFT1) {
		snprintf(buf, n, "%+.1f", raw / 100.0);
	} else {
		snprintf(buf, n, "%.1f", raw / 100.0);
	}
}

static void take_view(view_t* v, uint32_t now_ms) {
	memset(v, 0, sizeof(*v));
	klm_tune_t* c = tune_link_lock();
	tune_link_ensure(c, s_table);
	const klm_table_t* t = &c->t[s_table];
	v->ready = klm_tune_table_ready(c, s_table);
	v->loaded = klm_tune_rows_loaded(c, s_table);
	v->rows = t->rows;
	v->cols = t->cols;
	v->writable = t->writable;
	memcpy(v->axis, t->axis, sizeof(v->axis));
	v->last_op = c->last_op;
	v->last_status = c->last_status;
	v->last_ms = c->last_status_ms;
	v->result_counter = c->result_counter;

	if (v->ready) {
		v->vmin = INT32_MAX;
		v->vmax = INT32_MIN;
		for (int r = 0; r < t->rows; r++) {
			for (int col = 0; col < t->cols; col++) {
				const int32_t x = t->cell[r][col];
				v->vmin = x < v->vmin ? x : v->vmin;
				v->vmax = x > v->vmax ? x : v->vmax;
			}
		}
		for (int k = 0; k < W_ROWS; k++) {
			const int r = s_r0 + (W_ROWS - 1 - k);
			for (int col = 0; col < W_COLS; col++) {
				const int cc = s_c0 + col;
				if (r < t->rows && cc < t->cols) {
					v->win[k][col] = t->cell[r][cc];
					if ((t->pending[r] >> cc) & 1) {
						v->pend[k] |= 1u << col;
					}
				}
			}
		}
		if (s_sel_r >= 0 && s_sel_r < t->rows && s_sel_c < t->cols) {
			v->sel = t->cell[s_sel_r][s_sel_c];
		}
		/* LTFT moves while driving: re-read it every 2 s when the queue is quiet */
		if (s_table == KLM_TBL_LTFT1 && klm_tune_idle(c) && (uint32_t)(now_ms - s_last_ltft_refresh) > 2000) {
			s_last_ltft_refresh = now_ms;
			klm_tune_refresh_rows(c, KLM_TBL_LTFT1);
		}
	}

	/* after an apply or reset, what the ECU holds changed: read it again */
	if (c->result_counter != s_seen_result) {
		s_seen_result = c->result_counter;
		if (c->last_status == KLM_ST_OK && c->last_op == KLM_OP_LTFT_APPLY) {
			klm_tune_sync(c, KLM_TBL_VE);
			klm_tune_sync(c, KLM_TBL_LTFT1);
		} else if (c->last_status == KLM_ST_OK && c->last_op == KLM_OP_LTFT_RESET) {
			klm_tune_sync(c, KLM_TBL_LTFT1);
		}
	}
	tune_link_unlock();
}

static void update_status(const view_t* v, uint32_t now_ms) {
	const klm_ecu_state_t* e = &s_snap_copy.ecu;
	char buf[80];
	lv_color_t col = C_DIM;
	const bool recent = v->last_ms != 0 && (uint32_t)(now_ms - v->last_ms) < 5000;

	if (!s_snap_copy.ecu_link_ok) {
		snprintf(buf, sizeof(buf), "ECU absente");
		col = C_ALARM;
	} else if (e->seen[KLM_IDENT] && e->proto_minor < 1) {
		snprintf(buf, sizeof(buf), "Firmware ECU sans service de tables");
		col = C_WARN;
	} else if (e->tune_access == 2) {
		snprintf(buf, sizeof(buf), "Tables coupees dans l'ECU (KLM Dash tune access)");
		col = C_WARN;
	} else if (recent && v->last_status != KLM_ST_OK) {
		snprintf(buf, sizeof(buf), "%s", klm_tune_status_text(v->last_status));
		col = C_WARN;
	} else if (recent && v->last_op == KLM_OP_BURN) {
		snprintf(buf, sizeof(buf), "Sauvegarde demandee");
		col = HEX(0x97C459);
	} else if (recent && v->last_op == KLM_OP_LTFT_APPLY) {
		snprintf(buf, sizeof(buf), "LTFT reporte dans la VE, pense a Sauver");
		col = HEX(0x97C459);
	} else if (!v->ready) {
		snprintf(buf, sizeof(buf), "Lecture de la table %u/%u lignes", v->loaded, v->rows);
	} else if (e->burn_pending) {
		snprintf(buf, sizeof(buf), "Sauvegarde en attente (arret moteur)");
		col = C_WARN;
	} else if (!e->tune_write_allowed) {
		snprintf(buf, sizeof(buf), "Lecture seule");
	} else {
		snprintf(buf, sizeof(buf), s_snap_copy.demo ? "Demo : ECU simulee" : "Pret");
	}
	set_text(s_status, buf);
	static uint32_t col_cache;
	if (col_cache != lv_color_to_u32(col)) {
		col_cache = lv_color_to_u32(col);
		lv_obj_set_style_text_color(s_status, col, 0);
	}
}

void ui_tables_update(const dash_snapshot_t* snap, uint32_t now_ms) {
	s_snap_copy = *snap;
	view_t v;
	take_view(&v, now_ms);
	update_status(&v, now_ms);

	const klm_ecu_state_t* e = &snap->ecu;
	char buf[40];

	/* engine cursor: nearest bins */
	int cur_r = -1, cur_c = -1;
	if (v.ready && snap->ecu_link_ok) {
		const float load = s_table == KLM_TBL_IGN ? e->ign_load : e->ve_load;
		cur_c = klm_tune_nearest(v.axis[0], v.cols, e->rpm);
		cur_r = klm_tune_nearest(v.axis[1], v.rows, load);
		if (s_follow && cur_r >= 0 && cur_c >= 0) {
			if (cur_c < s_c0 || cur_c >= s_c0 + W_COLS) {
				s_c0 = clampi(cur_c - W_COLS / 2, 0, v.cols > W_COLS ? v.cols - W_COLS : 0);
			}
			if (cur_r < s_r0 || cur_r >= s_r0 + W_ROWS) {
				s_r0 = clampi(cur_r - W_ROWS / 2, 0, v.rows > W_ROWS ? v.rows - W_ROWS : 0);
			}
		}
	}

	for (int col = 0; col < W_COLS; col++) {
		const int cc = s_c0 + col;
		if (v.ready && cc < v.cols) {
			snprintf(buf, sizeof(buf), "%u", v.axis[0][cc]);
		} else {
			buf[0] = 0;
		}
		set_text(s_col_axis[col], buf);
	}
	for (int k = 0; k < W_ROWS; k++) {
		const int r = s_r0 + (W_ROWS - 1 - k);
		if (v.ready && r < v.rows) {
			snprintf(buf, sizeof(buf), "%u", v.axis[1][r]);
		} else {
			buf[0] = 0;
		}
		set_text(s_row_axis[k], buf);

		for (int col = 0; col < W_COLS; col++) {
			cell_t* c = &s_cells[k][col];
			const int cc = s_c0 + col;
			const bool inside = v.ready && r < v.rows && cc < v.cols;
			lv_color_t bg = HEX(0x1A1A1A), border, fg = C_TEXT;
			if (inside) {
				const int32_t x = v.win[k][col];
				fmt_cell(buf, sizeof(buf), x);
				if (s_table == KLM_TBL_LTFT1) {
					bg = ltft_color(x);
				} else {
					const float span = (float)(v.vmax - v.vmin);
					bg = ramp(span > 0 ? (x - v.vmin) / span : 0.5f);
				}
				if ((v.pend[k] >> col) & 1) {
					fg = C_WARN;
				}
			} else {
				buf[0] = 0;
			}
			border = bg;
			if (inside && r == cur_r && cc == cur_c) {
				border = C_TEXT;
			}
			if (inside && r == s_sel_r && cc == s_sel_c) {
				border = C_SEL;
			} else if (inside && s_zone && s_sel_r >= 0 && abs(r - s_sel_r) <= 1 && abs(cc - s_sel_c) <= 1) {
				border = HEX(0x0A6A88);
			}

			if (strcmp(c->shown, buf) != 0) {
				snprintf(c->shown, sizeof(c->shown), "%s", buf);
				lv_label_set_text(c->text, buf);
			}
			const uint32_t bgv = lv_color_to_u32(bg), bv = lv_color_to_u32(border), fv = lv_color_to_u32(fg);
			if (c->bg != bgv) {
				c->bg = bgv;
				lv_obj_set_style_bg_color(c->obj, bg, 0);
			}
			if (c->border != bv) {
				c->border = bv;
				lv_obj_set_style_border_color(c->obj, border, 0);
			}
			if (c->fg != fv) {
				c->fg = fv;
				lv_obj_set_style_text_color(c->text, fg, 0);
			}
		}
	}

	/* selected cell readout */
	if (v.ready && s_sel_r >= 0 && s_sel_r < v.rows && s_sel_c < v.cols) {
		snprintf(buf, sizeof(buf), "%u tr/min  charge %u", v.axis[0][s_sel_c], v.axis[1][s_sel_r]);
		set_text(s_sel_where, buf);
		fmt_cell(buf, sizeof(buf), v.sel);
		strncat(buf, s_table == KLM_TBL_IGN ? " deg" : " %", sizeof(buf) - strlen(buf) - 1);
		set_text(s_sel_value, buf);
	} else {
		set_text(s_sel_where, "Touche une case");
		set_text(s_sel_value, "--");
	}

	/* LTFT keys mirror the ECU state */
	static int8_t learn_c = -1, correct_c = -1, apply_c = -1;
	set_btn_on_cached(s_learn_btn, &learn_c, e->ltft_learn, HEX(0x085041));
	set_btn_on_cached(s_correct_btn, &correct_c, e->ltft_correct, HEX(0x085041));
	if (apply_c != (int8_t)e->stopped_10s) {
		apply_c = (int8_t)e->stopped_10s;
		lv_obj_set_style_bg_opa(s_apply_btn, e->stopped_10s ? LV_OPA_COVER : LV_OPA_40, 0);
	}
}
