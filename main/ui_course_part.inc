/*
 * COURSE page as a snapped grid (layout.h): rev counter, gear, value tiles and button tiles,
 * placed and sized freely. Edit mode: long press a tile (or DIAG > "Modifier COURSE"), drag to
 * move, tap to set content / size / alarms, tap a bottom-bar button to change its action.
 * Included by ui.c: it shares ui.c's helpers (box, label, tile_t, set_* caches, s_snap).
 */

#define GRID_GAP 8
#define GRID_Y 4
#define CELL_W ((BOARD_LCD_H_RES - 2 * PAD - (GRID_COLS - 1) * GRID_GAP) / GRID_COLS)
#define CELL_H ((PAGE_H - 2 * GRID_Y - (GRID_ROWS - 1) * GRID_GAP) / GRID_ROWS)
#define C_EDIT HEX(0x00C8FF)

static int cell_px_x(int gx) { return PAD + gx * (CELL_W + GRID_GAP); }
static int cell_px_y(int gy) { return GRID_Y + gy * (CELL_H + GRID_GAP); }
static int span_px_w(int w) { return w * CELL_W + (w - 1) * GRID_GAP; }
static int span_px_h(int h) { return h * CELL_H + (h - 1) * GRID_GAP; }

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

static void make_children_passive(lv_obj_t* o) {
	const uint32_t n = lv_obj_get_child_count(o);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_t* c = lv_obj_get_child(o, (int32_t)i);
		lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_add_flag(c, LV_OBJ_FLAG_EVENT_BUBBLE);
		make_children_passive(c);
	}
}

static bool s_editing;
static void enter_edit(void);

/* ------------------------------------------------------------------ action buttons (bar + tiles) */

typedef struct {
	lv_obj_t* obj;
	lv_obj_t* name;
	lv_obj_t* value;
	uint16_t action;
	char label[LAYOUT_LABEL_LEN]; /* custom text, "" = action name */
	uint32_t bg_cache, ring_cache, fg_cache;
	char name_shown[16];
} action_btn_t;

static uint8_t s_tc_cycle; /* last TC preset sent by a TC P- button, 0 = none yet */

static void action_fire(const action_t* a, lv_event_code_t code) {
	switch (a->kind) {
	case ACT_LATCH:
		if (code == LV_EVENT_CLICKED) {
			dash_state_set_latched((uint8_t)a->arg, !dash_state_get_latched((uint8_t)a->arg));
		}
		break;
	case ACT_HOLD:
		if (code == LV_EVENT_PRESSED) {
			dash_state_set_held((uint8_t)a->arg, true);
		} else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
			dash_state_set_held((uint8_t)a->arg, false);
		}
		break;
	case ACT_PULSE:
		if (code == LV_EVENT_CLICKED) {
			dash_state_pulse((uint8_t)a->arg, dash_now_ms());
		}
		break;
	case ACT_TC_CYCLE:
		if (code == LV_EVENT_CLICKED) {
			s_tc_cycle = (s_tc_cycle % 4) + 1;
			dash_state_set_tc_preset(s_tc_cycle);
		}
		break;
	case ACT_BBOX:
		if (code == LV_EVENT_CLICKED) {
			dash_state_bbox(a->arg);
		}
		break;
	}
}

static void action_btn_event_cb(lv_event_t* e) {
	if (s_editing) {
		return; /* edit mode: the tile / bar handlers take the touch */
	}
	action_btn_t* b = (action_btn_t*)lv_event_get_user_data(e);
	const action_t* a = action_get(b->action);
	if (a) {
		action_fire(a, lv_event_get_code(e));
	}
}

/* Creates the visual; size and position are the caller's. */
static void action_btn_create(action_btn_t* b, lv_obj_t* parent, int w, int h, bool big) {
	memset(b, 0, sizeof(*b));
	b->obj = box(parent, C_PILL, h < 60 ? h / 2 : TILE_RADIUS);
	lv_obj_set_size(b->obj, w, h);
	lv_obj_set_style_border_width(b->obj, 3, 0);
	lv_obj_set_style_border_color(b->obj, C_PILL, 0);
	lv_obj_set_style_bg_color(b->obj, HEX(0x3A3D44), LV_STATE_PRESSED);
	lv_obj_add_flag(b->obj, LV_OBJ_FLAG_CLICKABLE);
	b->name = label(b->obj, big ? &lv_font_montserrat_28 : &lv_font_montserrat_20, C_TEXT, "");
	b->value = label(b->obj, &lv_font_montserrat_14, C_DIM, "");
	lv_obj_align(b->name, LV_ALIGN_CENTER, 0, 0);
	lv_obj_align(b->value, LV_ALIGN_BOTTOM_MID, 0, -4);
	make_children_passive(b->obj);
	static const lv_event_code_t codes[] = { LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_CLICKED };
	for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
		lv_obj_add_event_cb(b->obj, action_btn_event_cb, codes[i], b);
	}
}

static void action_btn_bind(action_btn_t* b, uint16_t action, const char* text) {
	b->action = action;
	snprintf(b->label, sizeof(b->label), "%s", text ? text : "");
	b->bg_cache = b->ring_cache = b->fg_cache = 0;
	b->name_shown[0] = 0;
}

static void action_btn_update(action_btn_t* b) {
	const action_t* a = action_get(b->action);
	const klm_ecu_state_t* e = &s_snap.ecu;
	char name[16];
	char value[16] = "";

	if (b->label[0]) {
		snprintf(name, sizeof(name), "%s", b->label);
	} else if (!a) {
		snprintf(name, sizeof(name), "--");
	} else if (a->kind == ACT_TC_CYCLE) {
		snprintf(name, sizeof(name), s_tc_cycle ? "TC P%u" : "TC P-", s_tc_cycle);
	} else {
		snprintf(name, sizeof(name), "%s", a->name);
	}
	if (strcmp(name, b->name_shown) != 0) {
		snprintf(b->name_shown, sizeof(b->name_shown), "%s", name);
		lv_label_set_text(b->name, name);
	}
	if (a) {
		action_value_text(a, e, value, sizeof(value));
	}
	set_text(b->value, value);
	lv_obj_align(b->name, LV_ALIGN_CENTER, 0, value[0] ? -8 : 0);

	bool on = false;
	lv_color_t ring = C_PILL;
	if (a) {
		const int ecu = action_ecu_state(a, e);
		const bool link = s_snap.ecu_link_ok && e->dash_link_ok;
		switch (a->kind) {
		case ACT_LATCH: {
			const bool commanded = dash_state_get_latched((uint8_t)a->arg);
			on = commanded;
			/* ring = ECU feedback: green when it agrees, amber when commanded but not confirmed */
			if (commanded) {
				ring = (link && ecu == 1) ? C_OK_FG : C_WARN_FG;
			}
			break;
		}
		case ACT_HOLD:
			on = lv_obj_has_state(b->obj, LV_STATE_PRESSED);
			if (ecu == 1) ring = C_OK_FG;
			break;
		case ACT_BBOX:
			on = ecu == 1;
			break;
		default:
			break;
		}
	}
	set_bg(b->obj, &b->bg_cache, on && a ? HEX(a->color) : C_PILL, 0);
	if (s_editing) {
		ring = C_EDIT;
	}
	set_border(b->obj, &b->ring_cache, ring);
	set_fg(b->name, &b->fg_cache, a ? C_TEXT : C_SUBTLE);
}

/* ------------------------------------------------------------------ modal + chooser */

static lv_obj_t* s_modal;
static lv_obj_t* s_bar_row;
static action_btn_t s_bar[BAR_SLOTS];

/*
 * The modal is fully opaque and hides the pages and the bottom bar while open: with a
 * see-through backdrop LVGL re-blended the whole screen under every scrolled frame (slow lists).
 */
static void modal_close(void) {
	if (s_modal) {
		lv_obj_delete(s_modal);
		s_modal = NULL;
		lv_obj_remove_flag(s_tabview, LV_OBJ_FLAG_HIDDEN);
		if (s_bar_row) {
			lv_obj_remove_flag(s_bar_row, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static lv_obj_t* modal_open(int w, int h) {
	modal_close();
	s_modal = box(lv_layer_top(), C_BG, 0);
	lv_obj_set_size(s_modal, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
	lv_obj_add_flag(s_modal, LV_OBJ_FLAG_CLICKABLE); /* swallow touches behind the panel */
	lv_obj_add_flag(s_tabview, LV_OBJ_FLAG_HIDDEN);
	if (s_bar_row) {
		lv_obj_add_flag(s_bar_row, LV_OBJ_FLAG_HIDDEN);
	}
	lv_obj_t* panel = box(s_modal, C_TILE, 20);
	lv_obj_set_size(panel, w, h);
	lv_obj_center(panel);
	lv_obj_set_style_pad_all(panel, 14, 0);
	return panel;
}

static void modal_cancel_cb(lv_event_t* e) {
	(void)e;
	modal_close();
}

/*
 * Chooser: a row of category pills and a grid of choices for the selected category. Short
 * pages instead of one 90-entry list: almost nothing to scroll.
 */
#define CHOOSER_MAX_CATS 16

typedef struct {
	bool actions;            /* false: channels */
	int cat;                 /* selected category index */
	int cat_count;
	const char* cat_names[CHOOSER_MAX_CATS];
	lv_obj_t* cats;
	lv_obj_t* grid;
	uint16_t selected;       /* channel id or action id */
	void (*on_change)(void);
} chooser_t;

static chooser_t s_ch;
static const char* CAT_NAMES[CAT_COUNT] = { "Moteur", "Melange", "Pression", "Temp", "Elec", "ALS", "Essence" };

static int chooser_cat_of(uint16_t id) {
	if (!s_ch.actions) {
		return channel_get((uint8_t)id)->cat;
	}
	const action_t* a = action_get(id);
	if (!a) {
		return 0;
	}
	for (int i = 0; i < s_ch.cat_count; i++) {
		if (strcmp(s_ch.cat_names[i], a->group) == 0) {
			return i;
		}
	}
	return 0;
}

static void chooser_fill(void);

static void chooser_cat_cb(lv_event_t* e) {
	s_ch.cat = (int)(uintptr_t)lv_event_get_user_data(e);
	chooser_fill();
}

static void chooser_pick_cb(lv_event_t* e) {
	s_ch.selected = (uint16_t)(uintptr_t)lv_event_get_user_data(e);
	chooser_fill(); /* repaint the highlight */
	if (s_ch.on_change) {
		s_ch.on_change();
	}
}

static lv_obj_t* chooser_button(lv_obj_t* parent, const char* text, bool on, lv_color_t text_color, int w, int h,
	lv_event_cb_t cb, uintptr_t ud) {
	lv_obj_t* b = box(parent, on ? HEX(0x185FA5) : C_PILL, h / 2);
	lv_obj_set_size(b, w, h);
	lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_bg_color(b, HEX(0x3A3D44), LV_STATE_PRESSED);
	lv_obj_t* l = label(b, &lv_font_montserrat_16, on ? C_TEXT : text_color, text);
	lv_obj_set_width(l, w - 8);
	lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
	lv_obj_center(l);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)ud);
	return b;
}

static void chooser_fill(void) {
	lv_obj_clean(s_ch.cats);
	lv_obj_clean(s_ch.grid);
	for (int i = 0; i < s_ch.cat_count; i++) {
		chooser_button(s_ch.cats, s_ch.cat_names[i], i == s_ch.cat, C_DIM, 96, 34, chooser_cat_cb, (uintptr_t)i);
	}
	if (s_ch.actions) {
		chooser_button(s_ch.grid, "-- vide --", s_ch.selected == ACTION_NONE, C_DIM, 96, 44, chooser_pick_cb, ACTION_NONE);
		for (int i = 0; i < action_count(); i++) {
			const action_t* a = action_at(i);
			if (strcmp(a->group, s_ch.cat_names[s_ch.cat]) != 0) {
				continue;
			}
			chooser_button(s_ch.grid, a->name, a->id == s_ch.selected, lv_color_mix(HEX(a->color), C_TEXT, LV_OPA_40),
				96, 44, chooser_pick_cb, a->id);
		}
	} else {
		for (uint8_t id = 0; id < CH_COUNT; id++) {
			const channel_t* c = channel_get(id);
			if ((int)c->cat != s_ch.cat) {
				continue;
			}
			chooser_button(s_ch.grid, c->name, id == s_ch.selected, HEX(CAT[c->cat].title), 96, 44, chooser_pick_cb, id);
		}
	}
}

static lv_obj_t* flex_wrap(lv_obj_t* parent, int w, int h, int gap) {
	lv_obj_t* o = lv_obj_create(parent);
	lv_obj_set_size(o, w, h);
	lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(o, 0, 0);
	lv_obj_set_style_pad_all(o, 0, 0);
	lv_obj_set_style_pad_gap(o, gap, 0);
	lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_OFF);
	return o;
}

/* Builds the chooser in `parent` (w x h). */
static void chooser_create(lv_obj_t* parent, int w, int h, bool actions, uint16_t selected, void (*on_change)(void)) {
	memset(&s_ch, 0, sizeof(s_ch));
	s_ch.actions = actions;
	s_ch.selected = selected;
	s_ch.on_change = on_change;
	if (actions) {
		for (int i = 0; i < action_count() && s_ch.cat_count < CHOOSER_MAX_CATS; i++) {
			const char* g = action_at(i)->group;
			if (s_ch.cat_count == 0 || strcmp(s_ch.cat_names[s_ch.cat_count - 1], g) != 0) {
				s_ch.cat_names[s_ch.cat_count++] = g;
			}
		}
	} else {
		for (int i = 0; i < CAT_COUNT; i++) {
			s_ch.cat_names[s_ch.cat_count++] = CAT_NAMES[i];
		}
	}
	s_ch.cat = chooser_cat_of(selected);
	const int cats_h = actions ? 3 * 34 + 2 * 6 : 2 * 34 + 6;
	s_ch.cats = flex_wrap(parent, w, cats_h, 6);
	lv_obj_align(s_ch.cats, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_t* sep = box(parent, C_PILL, 0);
	lv_obj_set_size(sep, w, 2);
	lv_obj_align(sep, LV_ALIGN_TOP_LEFT, 0, cats_h + 6);
	s_ch.grid = flex_wrap(parent, w, h - cats_h - 16, 6);
	lv_obj_align(s_ch.grid, LV_ALIGN_TOP_LEFT, 0, cats_h + 14);
	chooser_fill();
}

/* ------------------------------------------------------------------ grid items */

typedef struct {
	lv_obj_t* root;
	uint8_t type;
	tile_t tile;                 /* ITEM_VALUE */
	lv_obj_t *rpm_bar, *rpm_value, *rpm_limit; /* ITEM_RPM */
	bool rpm_show_limit;
	uint32_t rpm_color_cache;
	int32_t rpm_range;
	lv_obj_t *gear, *speed;      /* ITEM_GEAR */
	action_btn_t btn;            /* ITEM_BUTTON */
	uint32_t edit_cache;
} item_view_t;

static lv_obj_t* s_course_page;
static item_view_t s_views[LAYOUT_MAX];
static int s_view_count;
static lv_obj_t* s_grid_marks[GRID_COLS * GRID_ROWS];

static void item_event_cb(lv_event_t* e);

/*
 * Rev counter tile, sized from its grid span (gw x gh cells), not from pixels: a 2-cell tile
 * with the 48 px font overlapped its "tr/min limite" text (photo 2026-12-04).
 */
static void build_rpm(item_view_t* v, int w, int h, int gw, int gh) {
	const lv_font_t* font = gh >= 2 ? &lv_font_montserrat_48
		: gw >= 4 ? &lv_font_montserrat_48
		: gw == 3 ? &lv_font_montserrat_36
		: &lv_font_montserrat_28;
	v->rpm_show_limit = gw >= 3;
	v->root = box(s_course_page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(v->root, w, h);
	lv_obj_set_style_pad_all(v->root, 10, 0);
	v->rpm_value = label(v->root, font, C_TEXT, "----");
	lv_obj_align(v->rpm_value, LV_ALIGN_TOP_LEFT, 2, gh >= 2 ? 0 : -6);
	v->rpm_limit = label(v->root, &lv_font_montserrat_14, C_DIM, "tr/min");
	lv_obj_align(v->rpm_limit, LV_ALIGN_TOP_RIGHT, 0, 0);
	v->rpm_bar = lv_bar_create(v->root);
	lv_obj_set_size(v->rpm_bar, LV_PCT(100), gh >= 2 ? h / 4 : (gw >= 4 ? 24 : 16));
	lv_obj_align(v->rpm_bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_bar_set_range(v->rpm_bar, 0, 8000);
	v->rpm_range = 8000;
	lv_obj_set_style_bg_color(v->rpm_bar, HEX(0x2C3038), LV_PART_MAIN); /* visible track */
	lv_obj_set_style_radius(v->rpm_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(v->rpm_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
}

static void build_gear(item_view_t* v, int w, int h) {
	v->root = box(s_course_page, C_TILE, TILE_RADIUS);
	lv_obj_set_size(v->root, w, h);
	v->gear = label(v->root, &lv_font_montserrat_48, C_TEXT, "N");
	v->speed = label(v->root, &lv_font_montserrat_20, HEX(0x5DCAA5), "---");
	lv_obj_t* kmh = label(v->root, &lv_font_montserrat_14, C_DIM, "km/h");
	if (w >= 2 * CELL_W) {
		lv_obj_align(v->gear, LV_ALIGN_LEFT_MID, 18, 0);
		lv_obj_align(v->speed, LV_ALIGN_RIGHT_MID, -16, -8);
		lv_obj_align(kmh, LV_ALIGN_RIGHT_MID, -16, 16);
	} else {
		lv_obj_align(v->gear, LV_ALIGN_LEFT_MID, 10, 0);
		lv_obj_align(v->speed, LV_ALIGN_TOP_RIGHT, -8, 12);
		lv_obj_align(kmh, LV_ALIGN_BOTTOM_RIGHT, -8, -12);
	}
}

static const lv_font_t* value_font(int gw, int gh) {
	if (gh >= 2) return &lv_font_montserrat_48;
	if (gw >= 2) return &lv_font_montserrat_36;
	return &lv_font_montserrat_28;
}

static void update_course(bool slow);

static void rebuild_course(void) {
	for (int i = 0; i < s_view_count; i++) {
		lv_obj_delete(s_views[i].root);
	}
	memset(s_views, 0, sizeof(s_views));
	s_view_count = 0;

	const layout_t* l = &settings()->layout;
	for (int i = 0; i < l->count; i++) {
		const layout_item_t* it = &l->items[i];
		item_view_t* v = &s_views[s_view_count++];
		v->type = it->type;
		const int w = span_px_w(it->w), h = span_px_h(it->h);
		switch (it->type) {
		case ITEM_RPM:
			build_rpm(v, w, h, it->w, it->h);
			break;
		case ITEM_GEAR:
			build_gear(v, w, h);
			break;
		case ITEM_BUTTON:
			action_btn_create(&v->btn, s_course_page, w, h, it->h >= 2 || it->w >= 2);
			action_btn_bind(&v->btn, it->id, it->label);
			v->root = v->btn.obj;
			break;
		default:
			v->tile = tile_create(s_course_page, w, h, value_font(it->w, it->h));
			tile_bind(&v->tile, (uint8_t)it->id, it->alarm_lo, it->alarm_hi);
			if (it->label[0]) {
				lv_label_set_text(v->tile.title, it->label);
			}
			v->root = v->tile.box;
			break;
		}
		lv_obj_set_pos(v->root, cell_px_x(it->x), cell_px_y(it->y));
		lv_obj_add_flag(v->root, LV_OBJ_FLAG_CLICKABLE);
		make_children_passive(v->root);
		static const lv_event_code_t codes[] = {
			LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_LONG_PRESSED,
		};
		for (size_t k = 0; k < sizeof(codes) / sizeof(codes[0]); k++) {
			lv_obj_add_event_cb(v->root, item_event_cb, codes[k], (void*)(uintptr_t)i);
		}
		if (s_editing) {
			lv_obj_set_style_outline_width(v->root, 2, 0);
			lv_obj_set_style_outline_color(v->root, C_EDIT, 0);
			lv_obj_set_style_outline_pad(v->root, 1, 0);
		}
	}
	/* fresh tiles show "--" until the next refresh: fill them now */
	update_course(true);
}

static void rebuild_async(void* p) {
	(void)p;
	rebuild_course();
}

static void create_course(lv_obj_t* page) {
	s_course_page = page;
	/* faint cell outlines, only shown while editing */
	for (int y = 0; y < GRID_ROWS; y++) {
		for (int x = 0; x < GRID_COLS; x++) {
			lv_obj_t* m = box(page, C_BG, 10);
			lv_obj_set_size(m, CELL_W, CELL_H);
			lv_obj_set_pos(m, cell_px_x(x), cell_px_y(y));
			lv_obj_set_style_border_width(m, 1, 0);
			lv_obj_set_style_border_color(m, HEX(0x2C3A44), 0);
			lv_obj_remove_flag(m, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_add_flag(m, LV_OBJ_FLAG_HIDDEN);
			s_grid_marks[y * GRID_COLS + x] = m;
		}
	}
	rebuild_course();
}

static const char* gear_text(int8_t gear) {
	static char buf[4];
	if (gear < 0) return "R";
	if (gear == 0) return "N";
	snprintf(buf, sizeof(buf), "%d", gear);
	return buf;
}

static void update_rpm(item_view_t* v, bool slow) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	const float max_rpm = (isnan(e->rev_limit_rpm) || e->rev_limit_rpm < 1000) ? 8000 : e->rev_limit_rpm;
	if (v->rpm_range != (int32_t)max_rpm) {
		v->rpm_range = (int32_t)max_rpm;
		lv_bar_set_range(v->rpm_bar, 0, v->rpm_range);
	}
	/* 25 rpm steps: no visible difference, far fewer redraws of the bar */
	lv_bar_set_value(v->rpm_bar, ((int32_t)fminf(rpm, max_rpm) / 25) * 25, LV_ANIM_OFF);
	lv_color_t c = C_RPM_OK;
	if (e->shift_light || e->cut_active) {
		c = FLASH_FAST ? C_RPM_SHIFT : HEX(0x501313); /* shift light: the bar flashes red at 5 Hz */
	} else if (rpm > max_rpm - 1500) {
		c = C_RPM_WARN;
	}
	set_bg(v->rpm_bar, &v->rpm_color_cache, c, LV_PART_INDICATOR);
	if (slow) {
		char buf[32];
		fmt_value(buf, sizeof(buf), "%.0f", isnan(e->rpm) ? NAN : roundf(e->rpm / 10) * 10);
		set_text(v->rpm_value, buf);
		if (v->rpm_show_limit) {
			snprintf(buf, sizeof(buf), "tr/min   limite %d", (int)max_rpm);
			set_text(v->rpm_limit, buf);
		}
	}
}

static void update_course(bool slow) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	for (int i = 0; i < s_view_count; i++) {
		item_view_t* v = &s_views[i];
		if (v->type == ITEM_RPM) {
			update_rpm(v, slow);
			continue;
		}
		if (!slow) {
			continue;
		}
		switch (v->type) {
		case ITEM_GEAR: {
			char buf[16];
			set_text(v->gear, gear_text(e->gear));
			fmt_value(buf, sizeof(buf), "%.0f", e->speed_kph);
			set_text(v->speed, buf);
			break;
		}
		case ITEM_BUTTON:
			action_btn_update(&v->btn);
			break;
		default:
			tile_update(&v->tile, false);
			break;
		}
	}
}

/* ------------------------------------------------------------------ item / bar panel (edit mode) */

static int s_panel_index;  /* layout item, or -1 for a bar slot */
static int s_panel_slot;   /* bar slot when s_panel_index == -1 */
static layout_item_t s_panel_item;
static lv_obj_t *s_panel_name, *s_panel_text, *s_panel_size, *s_panel_lo, *s_panel_hi, *s_panel_msg;
static lv_obj_t *s_kb_layer, *s_kb_ta;

static const char* panel_default_name(void) {
	const layout_item_t* it = &s_panel_item;
	switch (it->type) {
	case ITEM_VALUE: return channel_get((uint8_t)it->id)->name;
	case ITEM_BUTTON: {
		const action_t* a = action_get(it->id);
		return a ? a->name : "-- vide --";
	}
	case ITEM_RPM: return "Compte-tours";
	default: return "Rapport + vitesse";
	}
}

static void panel_refresh(void) {
	char buf[64];
	const layout_item_t* it = &s_panel_item;
	lv_label_set_text(s_panel_name, panel_default_name());
	if (it->type == ITEM_VALUE) {
		const channel_t* c = channel_get((uint8_t)it->id);
		lv_obj_set_style_text_color(s_panel_name, HEX(CAT[c->cat].title), 0);
		fmt_value(buf, sizeof(buf), c->fmt, channel_to_display((uint8_t)it->id, it->alarm_hi));
		lv_label_set_text(s_panel_hi, isnan(it->alarm_hi) ? "off" : buf);
		fmt_value(buf, sizeof(buf), c->fmt, channel_to_display((uint8_t)it->id, it->alarm_lo));
		lv_label_set_text(s_panel_lo, isnan(it->alarm_lo) ? "off" : buf);
	}
	if (s_panel_text) {
		snprintf(buf, sizeof(buf), "Texte : %s", it->label[0] ? it->label : "(auto)");
		lv_label_set_text(s_panel_text, buf);
	}
	if (s_panel_size) {
		snprintf(buf, sizeof(buf), "%u x %u", it->w, it->h);
		lv_label_set_text(s_panel_size, buf);
	}
}

static void panel_chooser_changed(void) {
	if (s_panel_item.type == ITEM_VALUE) {
		const channel_t* c = channel_get((uint8_t)s_ch.selected);
		s_panel_item.id = s_ch.selected;
		s_panel_item.alarm_lo = c->alarm_lo;
		s_panel_item.alarm_hi = c->alarm_hi;
	} else {
		s_panel_item.id = s_ch.selected;
	}
	panel_refresh();
}

/* user data: 0 w-, 1 w+, 2 h-, 3 h+ */
static void panel_size_cb(lv_event_t* e) {
	const int op = (int)(uintptr_t)lv_event_get_user_data(e);
	int w = s_panel_item.w, h = s_panel_item.h;
	if (op == 0) w--;
	if (op == 1) w++;
	if (op == 2) h--;
	if (op == 3) h++;
	uint8_t mw, mh;
	layout_min_size(s_panel_item.type, &mw, &mh);
	if (w < mw || h < mh) {
		lv_label_set_text(s_panel_msg, "Taille minimale");
		return;
	}
	if (!layout_fits(&settings()->layout, s_panel_index, s_panel_item.x, s_panel_item.y, w, h)) {
		lv_label_set_text(s_panel_msg, "Pas de place : deplace d'abord la tuile");
		return;
	}
	lv_label_set_text(s_panel_msg, "");
	s_panel_item.w = (uint8_t)w;
	s_panel_item.h = (uint8_t)h;
	panel_refresh();
}

/* user data: bit 0 = high, bits 1-2 = 0 minus, 1 plus, 2 off */
static void panel_alarm_cb(lv_event_t* e) {
	const uintptr_t code = (uintptr_t)lv_event_get_user_data(e);
	const bool high = code & 1;
	const int op = (int)(code >> 1);
	const uint8_t id = (uint8_t)s_panel_item.id;
	const channel_t* c = channel_get(id); /* display units: min, max, step */
	float* v = high ? &s_panel_item.alarm_hi : &s_panel_item.alarm_lo; /* stored units */
	if (op == 2) {
		*v = isnan(*v) ? channel_from_display(id, (c->min + c->max) / 2) : NAN;
	} else {
		float shown = isnan(*v) ? (c->min + c->max) / 2 : channel_to_display(id, *v);
		shown += (op == 1 ? 1 : -1) * c->step;
		shown = roundf(shown / c->step) * c->step; /* stay on the display grid (0.05 bar, 1 psi...) */
		*v = channel_from_display(id, shown);
	}
	panel_refresh();
}

/* ---- custom text: on-screen keyboard over the panel */

static void kb_close(void) {
	if (s_kb_layer) {
		lv_obj_delete(s_kb_layer);
		s_kb_layer = NULL;
		s_kb_ta = NULL;
	}
}

static void kb_event_cb(lv_event_t* e) {
	const lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_READY) {
		snprintf(s_panel_item.label, sizeof(s_panel_item.label), "%s", lv_textarea_get_text(s_kb_ta));
		kb_close();
		panel_refresh();
	} else if (code == LV_EVENT_CANCEL) {
		kb_close();
	}
}

static void kb_clear_cb(lv_event_t* e) {
	(void)e;
	s_panel_item.label[0] = 0;
	kb_close();
	panel_refresh();
}

static void panel_text_cb(lv_event_t* e) {
	(void)e;
	kb_close();
	s_kb_layer = box(lv_layer_top(), C_BG, 0);
	lv_obj_set_size(s_kb_layer, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
	lv_obj_add_flag(s_kb_layer, LV_OBJ_FLAG_CLICKABLE);

	lv_obj_t* t = label(s_kb_layer, &lv_font_montserrat_16, C_DIM, "Texte affiche (11 caracteres max, vide = automatique)");
	lv_obj_align(t, LV_ALIGN_TOP_LEFT, 20, 14);
	s_kb_ta = lv_textarea_create(s_kb_layer);
	lv_obj_set_size(s_kb_ta, 520, 60);
	lv_obj_align(s_kb_ta, LV_ALIGN_TOP_LEFT, 20, 44);
	lv_textarea_set_one_line(s_kb_ta, true);
	lv_textarea_set_max_length(s_kb_ta, LAYOUT_LABEL_LEN - 1);
	lv_obj_set_style_text_font(s_kb_ta, &lv_font_montserrat_28, 0);
	lv_textarea_set_text(s_kb_ta, s_panel_item.label[0] ? s_panel_item.label : panel_default_name());
	lv_obj_t* clear = pill_button(s_kb_layer, "Auto", 200, 56, C_PILL);
	lv_obj_align(clear, LV_ALIGN_TOP_RIGHT, -20, 46);
	lv_obj_add_event_cb(clear, kb_clear_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t* kb = lv_keyboard_create(s_kb_layer);
	lv_obj_set_size(kb, BOARD_LCD_H_RES, BOARD_LCD_V_RES - 120);
	lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_UPPER);
	lv_keyboard_set_textarea(kb, s_kb_ta);
	lv_obj_add_event_cb(kb, kb_event_cb, LV_EVENT_READY, NULL);
	lv_obj_add_event_cb(kb, kb_event_cb, LV_EVENT_CANCEL, NULL);
}

/* ---- validate / delete / cancel */

static void panel_ok_cb(lv_event_t* e) {
	(void)e;
	dash_settings_t* st = settings();
	if (s_panel_index < 0) {
		st->bar[s_panel_slot] = s_panel_item.id;
		memcpy(st->bar_label[s_panel_slot], s_panel_item.label, LAYOUT_LABEL_LEN);
		settings_save(st);
		action_btn_bind(&s_bar[s_panel_slot], st->bar[s_panel_slot], st->bar_label[s_panel_slot]);
		modal_close();
		return;
	}
	if (s_panel_index < st->layout.count) {
		st->layout.items[s_panel_index] = s_panel_item;
		settings_save(st);
	}
	modal_close();
	rebuild_course();
}

static void panel_delete_cb(lv_event_t* e) {
	(void)e;
	if (s_panel_index < 0) {
		/* bar slot: "Vider" */
		s_panel_item.id = ACTION_NONE;
		s_panel_item.label[0] = 0;
		panel_ok_cb(e);
		return;
	}
	layout_remove(&settings()->layout, s_panel_index);
	settings_save(settings());
	modal_close();
	rebuild_course();
}

static lv_obj_t* small_row(lv_obj_t* parent, const char* title) {
	lv_obj_t* r = row(parent, 300, 46, 6);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_t* t = label(r, &lv_font_montserrat_16, C_DIM, title);
	lv_obj_set_width(t, 78);
	return r;
}

static void build_panel(const char* title) {
	lv_obj_t* panel = modal_open(BOARD_LCD_H_RES - 20, BOARD_LCD_V_RES - 20);
	const int inner_h = BOARD_LCD_V_RES - 20 - 28;
	s_panel_size = s_panel_lo = s_panel_hi = NULL;

	const bool choose = s_panel_item.type == ITEM_VALUE || s_panel_item.type == ITEM_BUTTON;
	if (choose) {
		lv_obj_t* left = lv_obj_create(panel);
		lv_obj_set_size(left, 430, inner_h);
		lv_obj_align(left, LV_ALIGN_TOP_LEFT, 0, 0);
		lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(left, 0, 0);
		lv_obj_set_style_pad_all(left, 0, 0);
		lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);
		chooser_create(left, 430, inner_h, s_panel_item.type == ITEM_BUTTON, s_panel_item.id, panel_chooser_changed);
	}

	lv_obj_t* right = lv_obj_create(panel);
	lv_obj_set_size(right, 310, inner_h);
	lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
	lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(right, 0, 0);
	lv_obj_set_style_pad_all(right, 0, 0);
	lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(right, 6, 0);
	lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

	label(right, &lv_font_montserrat_14, C_DIM, title);
	s_panel_name = label(right, &lv_font_montserrat_20, C_TEXT, "");
	lv_obj_set_width(s_panel_name, 300);
	lv_label_set_long_mode(s_panel_name, LV_LABEL_LONG_DOT);

	/* the rev counter and the gear tile have no title to replace */
	s_panel_text = NULL;
	if (choose) {
		lv_obj_t* tr = row(right, 300, 46, 6);
		lv_obj_set_flex_flow(tr, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(tr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		s_panel_text = label(tr, &lv_font_montserrat_16, C_TEXT, "");
		lv_obj_set_width(s_panel_text, 180);
		lv_label_set_long_mode(s_panel_text, LV_LABEL_LONG_DOT);
		lv_obj_add_event_cb(pill_button(tr, "Texte", 110, 42, HEX(0x042C53)), panel_text_cb, LV_EVENT_CLICKED, NULL);
	}

	if (s_panel_index >= 0) {
		lv_obj_t* rw = small_row(right, "Largeur");
		lv_obj_add_event_cb(pill_button(rw, "-", 52, 40, C_PILL), panel_size_cb, LV_EVENT_CLICKED, (void*)0);
		lv_obj_add_event_cb(pill_button(rw, "+", 52, 40, C_PILL), panel_size_cb, LV_EVENT_CLICKED, (void*)1);
		s_panel_size = label(rw, &lv_font_montserrat_16, C_TEXT, "");
		lv_obj_t* rh = small_row(right, "Hauteur");
		lv_obj_add_event_cb(pill_button(rh, "-", 52, 40, C_PILL), panel_size_cb, LV_EVENT_CLICKED, (void*)2);
		lv_obj_add_event_cb(pill_button(rh, "+", 52, 40, C_PILL), panel_size_cb, LV_EVENT_CLICKED, (void*)3);
	}

	if (s_panel_item.type == ITEM_VALUE) {
		static const char* titles[2] = { "Al. basse", "Al. haute" };
		for (int high = 1; high >= 0; high--) {
			lv_obj_t* r = small_row(right, titles[high]);
			lv_obj_add_event_cb(pill_button(r, "-", 44, 40, C_PILL), panel_alarm_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((0 << 1) | high));
			lv_obj_t* v = label(r, &lv_font_montserrat_16, C_TEXT, "off");
			lv_obj_set_width(v, 60);
			lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
			lv_obj_add_event_cb(pill_button(r, "+", 44, 40, C_PILL), panel_alarm_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((1 << 1) | high));
			lv_obj_add_event_cb(pill_button(r, "off", 44, 40, C_PILL), panel_alarm_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)((2 << 1) | high));
			if (high) s_panel_hi = v; else s_panel_lo = v;
		}
	}
	s_panel_msg = label(right, &lv_font_montserrat_14, C_WARN_FG, "");

	/* bottom: Annuler / Valider, Suppr. (or Vider for a bar slot) */
	lv_obj_t* actions = row(right, 300, 52, 6);
	lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
	lv_obj_add_event_cb(pill_button(actions, s_panel_index < 0 ? "Vider" : "Suppr.", 90, 50, HEX(0x501313)),
		panel_delete_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(actions, "Annuler", 100, 50, C_PILL), modal_cancel_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(actions, "Valider", 98, 50, HEX(0x0F6E56)), panel_ok_cb, LV_EVENT_CLICKED, NULL);

	panel_refresh();
}

static void open_item_panel(int index) {
	layout_t* l = &settings()->layout;
	if (index < 0 || index >= l->count) {
		return;
	}
	s_panel_index = index;
	s_panel_item = l->items[index];
	build_panel(s_panel_item.type == ITEM_BUTTON ? "Bouton" : (s_panel_item.type == ITEM_VALUE ? "Valeur" : "Tuile"));
}

static void open_bar_panel(int slot) {
	s_panel_index = -1;
	s_panel_slot = slot;
	memset(&s_panel_item, 0, sizeof(s_panel_item));
	s_panel_item.type = ITEM_BUTTON;
	s_panel_item.id = settings()->bar[slot];
	memcpy(s_panel_item.label, settings()->bar_label[slot], LAYOUT_LABEL_LEN);
	char title[48];
	snprintf(title, sizeof(title), "Bouton %d de la barre du bas", slot + 1);
	build_panel(title);
}

static void open_item_panel_async(void* p) {
	open_item_panel((int)(uintptr_t)p);
}

/* ------------------------------------------------------------------ drag (edit mode) */

static int32_t s_drag_dx, s_drag_dy;
static bool s_dragged;

static void item_event_cb(lv_event_t* e) {
	const int i = (int)(uintptr_t)lv_event_get_user_data(e);
	const lv_event_code_t code = lv_event_get_code(e);
	layout_t* l = &settings()->layout;
	if (i >= l->count || i >= s_view_count) {
		return;
	}
	const layout_item_t* it = &l->items[i];
	lv_obj_t* o = s_views[i].root;

	if (!s_editing) {
		/* buttons keep long press for themselves (PIT is hold-to-activate) */
		if (code == LV_EVENT_LONG_PRESSED && it->type != ITEM_BUTTON) {
			enter_edit();
		}
		return;
	}

	switch (code) {
	case LV_EVENT_PRESSED:
		s_drag_dx = s_drag_dy = 0;
		s_dragged = false;
		lv_obj_move_foreground(o);
		break;
	case LV_EVENT_PRESSING: {
		lv_point_t v;
		lv_indev_get_vect(lv_indev_active(), &v);
		s_drag_dx += v.x;
		s_drag_dy += v.y;
		if (!s_dragged && (abs(s_drag_dx) + abs(s_drag_dy)) > 14) {
			s_dragged = true;
		}
		if (s_dragged) {
			lv_obj_set_pos(o, cell_px_x(it->x) + s_drag_dx, cell_px_y(it->y) + s_drag_dy);
		}
		break;
	}
	case LV_EVENT_RELEASED:
		if (s_dragged) {
			/* snap to the nearest cell; refused (overlap / outside) = back where it was */
			const float fx = (float)(cell_px_x(it->x) + s_drag_dx - PAD) / (CELL_W + GRID_GAP);
			const float fy = (float)(cell_px_y(it->y) + s_drag_dy - GRID_Y) / (CELL_H + GRID_GAP);
			if (layout_move(l, i, (int)lroundf(fx), (int)lroundf(fy))) {
				settings_save(settings());
			}
			lv_async_call(rebuild_async, NULL);
		} else {
			lv_async_call(open_item_panel_async, (void*)(uintptr_t)i);
		}
		s_dragged = false;
		break;
	case LV_EVENT_PRESS_LOST:
		s_dragged = false;
		lv_async_call(rebuild_async, NULL);
		break;
	default:
		break;
	}
}

/* ------------------------------------------------------------------ bottom bar */

static void bar_edit_cb(lv_event_t* e) {
	if (!s_editing) {
		return;
	}
	open_bar_panel((int)(uintptr_t)lv_event_get_user_data(e));
}

static void create_button_bar(lv_obj_t* scr) {
	lv_obj_t* bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, BAR_H, 0);
	s_bar_row = bar;
	lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	for (int i = 0; i < BAR_SLOTS; i++) {
		action_btn_create(&s_bar[i], bar, 124, 54, false);
		action_btn_bind(&s_bar[i], settings()->bar[i], settings()->bar_label[i]);
		lv_obj_add_event_cb(s_bar[i].obj, bar_edit_cb, LV_EVENT_CLICKED, (void*)(uintptr_t)i);
	}
}

static void update_button_bar(void) {
	for (int i = 0; i < BAR_SLOTS; i++) {
		action_btn_update(&s_bar[i]);
	}
}

/* ------------------------------------------------------------------ edit mode */

static lv_obj_t* s_edit_bar;

static void set_edit_visuals(bool on) {
	for (int k = 0; k < GRID_COLS * GRID_ROWS; k++) {
		if (on) {
			lv_obj_remove_flag(s_grid_marks[k], LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_add_flag(s_grid_marks[k], LV_OBJ_FLAG_HIDDEN);
		}
	}
	lv_obj_t* content = lv_tabview_get_content(s_tabview);
	if (on) {
		lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE); /* no page swipe while dragging */
		lv_obj_add_flag(s_status_bar, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_remove_flag(s_status_bar, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		s_bar[i].ring_cache = 0; /* repaint rings */
	}
}

static void enter_edit(void) {
	if (s_editing) {
		return;
	}
	s_editing = true;
	lv_tabview_set_active(s_tabview, PAGE_COURSE, LV_ANIM_OFF);
	set_edit_visuals(true);
	lv_async_call(rebuild_async, NULL);
}

static void exit_edit_cb(lv_event_t* e) {
	(void)e;
	s_editing = false;
	settings_save(settings());
	set_edit_visuals(false);
	lv_async_call(rebuild_async, NULL);
}

static void notice(const char* text) {
	lv_obj_t* panel = modal_open(460, 200);
	lv_obj_t* l = label(panel, &lv_font_montserrat_20, C_TEXT, text);
	lv_obj_set_width(l, 420);
	lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
	lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 10);
	lv_obj_t* ok = pill_button(panel, "OK", 160, 52, C_PILL);
	lv_obj_align(ok, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_add_event_cb(ok, modal_cancel_cb, LV_EVENT_CLICKED, NULL);
}

static void add_item(layout_item_t it) {
	const int i = layout_add(&settings()->layout, it);
	if (i < 0) {
		notice("Plus de place sur la page : supprime ou reduis une tuile.");
		return;
	}
	settings_save(settings());
	rebuild_course();
	open_item_panel(i);
}

static void add_value_cb(lv_event_t* e) {
	(void)e;
	add_item(settings_value_item(CH_RPM, 0, 0, 2, 1));
}

static void add_button_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_BUTTON, .w = 1, .h = 1, .id = ACTION_NONE, .alarm_lo = NAN, .alarm_hi = NAN };
	add_item(it);
}

static void add_rpm_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_RPM, .w = 4, .h = 1, .alarm_lo = NAN, .alarm_hi = NAN };
	add_item(it);
}

static void add_gear_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_GEAR, .w = 1, .h = 1, .alarm_lo = NAN, .alarm_hi = NAN };
	add_item(it);
}

static void layout_reset_cb(lv_event_t* e) {
	(void)e;
	settings_default_layout(settings());
	settings_default_bar(settings());
	settings_save(settings());
	memset(settings()->bar_label, 0, sizeof(settings()->bar_label));
	settings_save(settings());
	for (int i = 0; i < BAR_SLOTS; i++) {
		action_btn_bind(&s_bar[i], settings()->bar[i], settings()->bar_label[i]);
	}
	rebuild_course();
}

static void create_edit_bar(lv_obj_t* scr) {
	s_edit_bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, STATUS_H, 6);
	lv_obj_align(s_edit_bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_flex_flow(s_edit_bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s_edit_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "+ Valeur", 112, 44, HEX(0x042C53)), add_value_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "+ Bouton", 112, 44, HEX(0x042C53)), add_button_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "+ RPM", 88, 44, C_PILL), add_rpm_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "+ Rapport", 108, 44, C_PILL), add_gear_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "Defaut", 88, 44, C_PILL), layout_reset_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(s_edit_bar, "Fini", 88, 44, HEX(0x0F6E56)), exit_edit_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
}
