/*
 * Every user page is a snapped grid (layout.h): rev counter, gear, value, button and status
 * tiles, placed and sized freely. Edit mode: long press a tile or an empty spot of the page (or
 * DIAG > "Modifier les pages"), drag to move, tap to set content / size / alarms, tap a
 * bottom-bar button to change its action, tap the page name to rename it. < > switch pages.
 * Included by ui.c: it shares ui.c's helpers (box, label, tile_t, set_* caches, s_snap).
 */

#define GRID_GAP 8
#define GRID_Y 4
#define CELL_W ((BOARD_LCD_H_RES - 2 * PAD - (GRID_COLS - 1) * GRID_GAP) / GRID_COLS)
#define CELL_H ((PAGE_H - 2 * GRID_Y - (GRID_ROWS - 1) * GRID_GAP) / GRID_ROWS)
#define C_EDIT HEX(0x00C8FF)
/* Cells taller than the 800x480 ones (82 px): the 1024x600 P4 screen gets 112 px, one font size up */
#define BIG_CELLS (CELL_H >= 100)
/* Item panel: chooser on the left takes what the 310 px settings column leaves */
#define PANEL_RIGHT_W 310
#define PANEL_LEFT_W (BOARD_LCD_H_RES - 20 - 28 - PANEL_RIGHT_W - 10)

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
	lv_obj_t* gloss;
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
	b->gloss = gloss_add(b->obj, w, h, h < 60 ? h / 2 : TILE_RADIUS, GLOSS_BUTTON);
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
		snprintf(name, sizeof(name), "%s", T(a->name));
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
	bool unused = false;
	lv_color_t ring = C_PILL;
	/* v1.3: the ECU's own view of the function (B+0x0F), the button box included */
	const int fn = action_fn_state(a, e);
	if (a && fn >= 0 && s_snap.ecu_link_ok) {
		/* background = on (held by this dash or the box), ring = green when the ECU acts on it,
		   amber when held but not acting yet; no ECU function set to this input: greyed out */
		on = fn >= KLM_FN_ON || (a->kind == ACT_HOLD && lv_obj_has_state(b->obj, LV_STATE_PRESSED));
		ring = fn == KLM_FN_ENGAGED ? C_OK_FG : fn == KLM_FN_ON ? C_WARN_FG : C_PILL;
		unused = fn == KLM_FN_UNUSED;
	} else if (a) {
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
	set_fg(b->name, &b->fg_cache, a && !unused ? C_TEXT : C_SUBTLE);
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

enum { CHOOSE_VALUE, CHOOSE_ACTION, CHOOSE_STATUS };

typedef struct {
	uint8_t kind;            /* CHOOSE_* */
	int cat;                 /* selected category index */
	int cat_count;
	const char* cat_names[CHOOSER_MAX_CATS];
	lv_obj_t* cats;
	lv_obj_t* grid;
	uint16_t selected;       /* channel, action or indicator id */
	bool allow_none;         /* CHOOSE_STATUS for a tile's dot: offers "-- aucun --" (id 0) */
	void (*on_change)(void);
} chooser_t;

static chooser_t s_ch;
static const char* CAT_NAMES[CAT_COUNT] = { "Moteur", "Melange", "Pression", "Temp", "Elec", "ALS", "Essence" };

static int chooser_cat_of(uint16_t id) {
	if (s_ch.kind == CHOOSE_VALUE) {
		return channel_get((uint8_t)id)->cat;
	}
	const char* group = NULL;
	if (s_ch.kind == CHOOSE_ACTION) {
		const action_t* a = action_get(id);
		group = a ? a->group : NULL;
	} else {
		const indicator_t* ind = indicator_get(id);
		group = ind ? ind->group : NULL;
	}
	for (int i = 0; group && i < s_ch.cat_count; i++) {
		if (strcmp(s_ch.cat_names[i], group) == 0) {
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
	if (s_ch.kind == CHOOSE_STATUS) {
		if (s_ch.allow_none) {
			chooser_button(s_ch.grid, "-- aucun --", s_ch.selected == 0, C_DIM, 96, 44, chooser_pick_cb, 0);
		}
		for (int i = 0; i < indicator_count(); i++) {
			const indicator_t* ind = indicator_at(i);
			if (strcmp(ind->group, s_ch.cat_names[s_ch.cat]) != 0) {
				continue;
			}
			chooser_button(s_ch.grid, ind->name, ind->id == s_ch.selected, HEX(ind->on_fg), 96, 44, chooser_pick_cb, ind->id);
		}
	} else if (s_ch.kind == CHOOSE_ACTION) {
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
static void chooser_add_group(const char* g) {
	if (s_ch.cat_count < CHOOSER_MAX_CATS && (s_ch.cat_count == 0 || strcmp(s_ch.cat_names[s_ch.cat_count - 1], g) != 0)) {
		s_ch.cat_names[s_ch.cat_count++] = g;
	}
}

static void chooser_create(lv_obj_t* parent, int w, int h, uint8_t kind, uint16_t selected, void (*on_change)(void),
	bool allow_none) {
	memset(&s_ch, 0, sizeof(s_ch));
	s_ch.allow_none = allow_none;
	s_ch.kind = kind;
	s_ch.selected = selected;
	s_ch.on_change = on_change;
	if (kind == CHOOSE_ACTION) {
		for (int i = 0; i < action_count(); i++) {
			chooser_add_group(action_at(i)->group);
		}
	} else if (kind == CHOOSE_STATUS) {
		for (int i = 0; i < indicator_count(); i++) {
			chooser_add_group(indicator_at(i)->group);
		}
	} else {
		for (int i = 0; i < CAT_COUNT; i++) {
			s_ch.cat_names[s_ch.cat_count++] = CAT_NAMES[i];
		}
	}
	s_ch.cat = chooser_cat_of(selected);
	const int per_row = (w + 6) / (96 + 6); /* category pills are 96 px with 6 px gaps */
	const int rows = (s_ch.cat_count + per_row - 1) / per_row;
	const int cats_h = rows * 34 + (rows - 1) * 6;
	s_ch.cats = flex_wrap(parent, w, cats_h, 6);
	lv_obj_align(s_ch.cats, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_t* sep = box(parent, C_PILL, 0);
	lv_obj_set_size(sep, w, 2);
	lv_obj_align(sep, LV_ALIGN_TOP_LEFT, 0, cats_h + 6);
	s_ch.grid = flex_wrap(parent, w, h - cats_h - 16, 6);
	lv_obj_align(s_ch.grid, LV_ALIGN_TOP_LEFT, 0, cats_h + 14);
	chooser_fill();
}

/* ------------------------------------------------------------------ round gauges (DIAL, TACH) */

/*
 * The look of the epicEFI TunerStudio dash: black disc, grey halo around a black hub, white ticks,
 * a needle that only covers the outer ring (the hub stays free for the number), red zones on the
 * rim. One object draws ring + ticks + zones + numbers in its draw event (no per-tick objects); the
 * needle is an lv_line child, so a move only redraws its own box.
 */
typedef struct {
	lv_obj_t* disc;        /* black circle */
	lv_obj_t* canvas;      /* the still part of the dial, painted once (gauge_bake) */
	lv_draw_buf_t* buf;
	const char* unit;      /* DIAL: unit painted under the value */
	const lv_font_t* value_font;
	lv_obj_t* needle;
	lv_point_precise_t pts[2];
	lv_obj_t *value, *title;
	lv_obj_t* gear_box;    /* TACH */
	lv_obj_t* ring;        /* red ring shown while flashing (shift light, dial alarm) */
	lv_obj_t* dots[10];    /* TACH: shift lights above the dial, if there is room */
	int ndots;
	lv_obj_t* rpm_text;    /* TACH: digital rpm under the dial, if there is room */
	lv_obj_t* cap;         /* classic style: the hub over the needle's pivot */
	bool classic;          /* STYLE_CLASSIC: silver bezel, numbers, needle from the centre */
	uint8_t channel;       /* DIAL */
	bool tach;
	float lo, hi;          /* scale, display units (TACH: thousands of rpm) */
	float zone_lo, zone_hi; /* red zones, display units, NAN = none */
	float alarm_lo, alarm_hi; /* DIAL: stored units */
	int16_t start, sweep;  /* degrees, 0 = 3 o'clock, clockwise */
	int16_t r;             /* disc radius */
	int16_t needle_deci;   /* last needle angle, 0.1 degree, -32768 = none */
	int8_t dot_lit;        /* -1 unknown */
	uint32_t value_cache, border_cache, dot_cache;
	int32_t rpm_max;       /* TACH: scale top, rpm */
	int32_t rpm_limit;
} gauge_t;

#define RING_CACHE 8
typedef struct {
	uint16_t d;
	lv_image_dsc_t dsc;
} ring_t;
static ring_t s_ring[RING_CACHE];
static int s_ring_count;

/* Grey halo around a black hub as an A8 image (drawn white), eased and dithered like the sheen. */
static const lv_image_dsc_t* ring_get(int d) {
	for (int i = 0; i < s_ring_count; i++) {
		if (s_ring[i].d == d) {
			return &s_ring[i].dsc;
		}
	}
	if (s_ring_count >= RING_CACHE || d < 16) {
		return NULL;
	}
	uint8_t* px = malloc((size_t)d * (size_t)d);
	if (!px) {
		return NULL;
	}
	const float r0 = (float)d / 2.0f;
	for (int y = 0; y < d; y++) {
		for (int x = 0; x < d; x++) {
			const float dx = (float)x + 0.5f - r0, dy = (float)y + 0.5f - r0;
			const float dist = sqrtf(dx * dx + dy * dy);
			const float r = dist / r0;
			float cover = r0 - dist; /* anti-aliased outer edge */
			cover = cover < 0.0f ? 0.0f : (cover > 1.0f ? 1.0f : cover);
			const float k = (r - 0.62f) / 0.21f;
			float a = 74.0f * expf(-k * k); /* halo peak, about 30 % white */
			float hub = (r - 0.33f) / 0.10f; /* black hub, soft edge */
			hub = hub < 0.0f ? 0.0f : (hub > 1.0f ? 1.0f : hub);
			a *= hub * hub * (3.0f - 2.0f * hub);
			const float amp = SHEEN_DITHER * (a < SHEEN_DITHER ? a / SHEEN_DITHER : 1.0f);
			float v = (a + ((BAYER4[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f) * amp) * cover;
			px[y * d + x] = (uint8_t)(v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v + 0.5f));
		}
	}
	ring_t* c = &s_ring[s_ring_count++];
	c->d = (uint16_t)d;
	memset(&c->dsc, 0, sizeof(c->dsc));
	c->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	c->dsc.header.cf = LV_COLOR_FORMAT_A8;
	c->dsc.header.w = (uint32_t)d;
	c->dsc.header.h = (uint32_t)d;
	c->dsc.header.stride = (uint32_t)d;
	c->dsc.data_size = (uint32_t)(d * d);
	c->dsc.data = px;
	return &c->dsc;
}

static float gauge_angle(const gauge_t* g, float v) {
	float f = (g->hi > g->lo && !isnan(v)) ? (v - g->lo) / (g->hi - g->lo) : 0.0f;
	f = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
	return (float)g->start + f * (float)g->sweep;
}

static void polar(float cx, float cy, float r, float deg, lv_value_precise_t* x, lv_value_precise_t* y) {
	const float a = deg * 3.14159265f / 180.0f;
	*x = (lv_value_precise_t)(cx + r * cosf(a));
	*y = (lv_value_precise_t)(cy + r * sinf(a));
}

static void gauge_zone(lv_layer_t* layer, const gauge_t* g, float cx, float cy, float from, float to, int width) {
	if (isnan(from) || isnan(to) || to <= from) {
		return;
	}
	lv_draw_arc_dsc_t ad;
	lv_draw_arc_dsc_init(&ad);
	ad.center.x = (int32_t)cx;
	ad.center.y = (int32_t)cy;
	ad.radius = (uint16_t)(g->r * 0.96f);
	ad.width = width;
	ad.color = HEX(0xFF3B30);
	ad.start_angle = (lv_value_precise_t)gauge_angle(g, from);
	ad.end_angle = (lv_value_precise_t)gauge_angle(g, to);
	lv_draw_arc(layer, &ad);
}

/* colour of the digits drawn on a dial face: white, or the analog theme's (amber at night...) */
static lv_color_t face_text(const gauge_t* g) {
	return g->classic ? HEX(theme()->inner) : C_TEXT;
}

static void paint_text_opa(lv_layer_t* layer, const lv_font_t* font, lv_color_t color, lv_opa_t opa, const char* text,
                           float x, float y) {
	lv_draw_label_dsc_t td;
	lv_draw_label_dsc_init(&td);
	td.font = font;
	td.color = color;
	td.opa = opa;
	td.align = LV_TEXT_ALIGN_CENTER;
	td.text = text;
	td.text_local = 1;
	lv_point_t sz;
	lv_text_get_size(&sz, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_area_t ta = { (int32_t)x - sz.x / 2 - 1, (int32_t)y - sz.y / 2, (int32_t)x + sz.x / 2 + 1, (int32_t)y + sz.y / 2 };
	lv_draw_label(layer, &td, &ta);
}

static void paint_text(lv_layer_t* layer, const lv_font_t* font, lv_color_t color, const char* text, float x, float y) {
	paint_text_opa(layer, font, color, LV_OPA_COVER, text, x, y);
}

static void ring_arc_caps(lv_layer_t* layer, float cx, float cy, float r, int width, uint32_t rgb, int a0, int a1, bool round);

static void ring_arc(lv_layer_t* layer, float cx, float cy, float r, int width, uint32_t rgb, int a0, int a1) {
	ring_arc_caps(layer, cx, cy, r, width, rgb, a0, a1, false);
}

/* A band from a0 to a1 with a round end where it meets the end of the scale (cap0 at a0, cap1 at a1)
   and a square one where it meets another colour of the same band. */
static void band_arc(lv_layer_t* layer, float cx, float cy, float r, int width, uint32_t rgb, int a0, int a1, bool cap0,
                     bool cap1) {
	ring_arc(layer, cx, cy, r, width, rgb, a0, a1);
	if (cap0) ring_arc_caps(layer, cx, cy, r, width, rgb, a0, a0 + 1, true);
	if (cap1) ring_arc_caps(layer, cx, cy, r, width, rgb, a1 - 1, a1, true);
}

static void ring_arc_caps(lv_layer_t* layer, float cx, float cy, float r, int width, uint32_t rgb, int a0, int a1, bool round) {
	lv_draw_arc_dsc_t ad;
	lv_draw_arc_dsc_init(&ad);
	ad.rounded = round;
	ad.center.x = (int32_t)cx;
	ad.center.y = (int32_t)cy;
	ad.radius = (uint16_t)r;
	ad.width = width;
	ad.color = HEX(rgb);
	ad.start_angle = a0;
	ad.end_angle = a1;
	lv_draw_arc(layer, &ad);
}

/* A carbon weave inside radius r: 2x2 twill of small cells, two dark greys, a thin edge ring.
   Painted once with the dial (gauge_bake), so the few hundred small rectangles cost nothing later. */
static void carbon_disc(lv_layer_t* layer, float cx, float cy, float r) {
	if (r < 8) return;
	lv_draw_rect_dsc_t d;
	lv_draw_rect_dsc_init(&d);
	d.bg_color = HEX(0x141414);
	d.radius = LV_RADIUS_CIRCLE;
	lv_area_t a = { (int32_t)(cx - r), (int32_t)(cy - r), (int32_t)(cx + r) - 1, (int32_t)(cy + r) - 1 };
	lv_draw_rect(layer, &d, &a);
	d.radius = 0;
	const int c = r >= 90 ? 5 : r >= 45 ? 4 : 3; /* cell size in px */
	const int n = (int)(r / (float)c) + 1;
	for (int j = -n; j <= n; j++) {
		for (int i = -n; i <= n; i++) {
			const float x = (float)(i * c) + c * 0.5f, y = (float)(j * c) + c * 0.5f;
			if (x * x + y * y > (r - (float)c) * (r - (float)c)) continue;
			const int k = ((i + j) % 4 + 4) % 4; /* diagonal twill: two light cells, two dark */
			if (k >= 2) continue;
			d.bg_color = HEX(k ? 0x262626 : 0x2E2E2E);
			lv_area_t ca = { (int32_t)(cx + (float)(i * c)), (int32_t)(cy + (float)(j * c)), (int32_t)(cx + (float)(i * c)) + c - 2,
			                 (int32_t)(cy + (float)(j * c)) + c - 1 };
			lv_draw_rect(layer, &d, &ca);
		}
	}
	ring_arc(layer, cx, cy, r, 2, 0x4A4A4A, 0, 360);
}

/* "8", "12.5", "-40": a scale number as short as the value allows */
static void scale_number(char* buf, size_t n, float v) {
	if (fabsf(v - roundf(v)) < 0.05f) snprintf(buf, n, "%d", (int)lroundf(v));
	else snprintf(buf, n, "%.1f", (double)v);
}

/*
 * Analog themes (STYLE_CLASSIC and after, palette from theme()): a bezel (silver lit from above or a
 * plain ring), the face, an optional coloured band along the scale, minor and major ticks with
 * numbers inside them, the red zone (a band inside the ticks, or filling the band). The needle
 * pivots on the centre (gauge_needle) under a hub (gauge_disc); readouts sit in the part the needle
 * never sweeps, which the band leaves dark.
 */
static void gauge_paint_classic(lv_layer_t* layer, const gauge_t* g, float cx, float cy) {
	const theme_t* th = theme();
	const float R = (float)g->r;
	const int bw = R >= 100 ? 7 : R >= 60 ? 5 : 4; /* bezel width */
	if (th->face) { /* the face, under everything */
		lv_draw_rect_dsc_t fd;
		lv_draw_rect_dsc_init(&fd);
		fd.bg_color = HEX(th->face);
		fd.radius = LV_RADIUS_CIRCLE;
		lv_area_t fa = { (int32_t)(cx - R), (int32_t)(cy - R), (int32_t)(cx + R) - 1, (int32_t)(cy + R) - 1 };
		lv_draw_rect(layer, &fd, &fa);
	}
	if (th->chrome) {
		ring_arc(layer, cx, cy, R, bw + 2, 0x2A2A2A, 0, 360);            /* dark outer edge */
		ring_arc(layer, cx, cy, R - 1, bw, 0x8E8E8E, 0, 360);            /* metal */
		ring_arc(layer, cx, cy, R - 1, bw, 0xC9C9C9, 200, 340);          /* light from above */
		ring_arc(layer, cx, cy, R - 1, bw / 2 + 1, 0xF0F0F0, 235, 305); /* highlight */
		ring_arc(layer, cx, cy, R - 1, bw, 0x5C5C5C, 25, 155);           /* shade below */
	} else {
		ring_arc(layer, cx, cy, R, bw, th->bezel, 0, 360);
	}
	ring_arc(layer, cx, cy, R - 1 - bw, 1, 0x1E1E1E, 0, 360); /* inner edge */

	const float rt = R - (float)bw - R * 0.05f; /* tick outer radius */
	const bool band = th->band != 0;
	/* ticks outside the band (th->tick): the band holds only the numbers, at full size */
	const bool outer_ticks = band && th->tick != 0;
	/* otherwise numbers one size smaller on a band, so that the band stays a ring around a dark centre */
	const bool small_nums = band && !outer_ticks;
	const lv_font_t* nf = R >= 150 ? (small_nums ? &lv_font_montserrat_28 : &lv_font_montserrat_36)
	                    : R >= 100 ? (small_nums ? &lv_font_montserrat_20 : &lv_font_montserrat_28)
	                    : R >= 60 ? &lv_font_montserrat_16 : &lv_font_montserrat_14;
	const float fh = (float)lv_font_get_line_height(nf);
	/* outer edge of the band: over the ticks, or just inside them */
	const float rb = outer_ticks ? rt - R * 0.13f - R * 0.03f : rt + R * 0.03f;
	const float rn = outer_ticks ? rb - fh * 0.66f : rt - R * 0.13f - fh * 0.62f; /* number centres */
	const int a0 = g->start, a1 = g->start + g->sweep;
	/* the band holds ticks and numbers on the rev counter and big dials; on a small dial only the ticks
	   (a thick band would reach the value), the numbers then sit on the face. With the ticks outside,
	   the band is there for the numbers. */
	const bool nums_on_band = band && (g->tach || R >= 100 || outer_ticks);
	/* a dial's numbers can be 3 digits wide (225 km/h): more room inwards than one digit */
	const float inward = g->tach ? fh * 0.62f : fh * 0.62f + R * 0.10f;
	const int bandw = nums_on_band ? (int)(rb - (rn - inward)) : (int)(R * 0.19f);
	const uint32_t num_ink = band && !nums_on_band ? th->inner : th->ink;
	/* round ends on the rev counter; on a dial they would reach into the value under the hub */
	const bool caps = g->tach;
	if (th->carbon && band) carbon_disc(layer, cx, cy, rb - (float)bandw + 2.0f);
	if (band) band_arc(layer, cx, cy, rb, bandw, th->band, a0, a1, caps, caps);

	/* red zone: fills the band, or a band just inside the ticks; with the ticks outside, under the
	   ticks plus a strip along the band's edge */
	for (int z = 0; z < 2; z++) {
		const float from = z ? g->zone_hi : g->lo, to = z ? g->hi : g->zone_lo;
		if (isnan(from) || isnan(to) || to <= from) continue;
		const int z0 = (int)gauge_angle(g, from), z1 = (int)gauge_angle(g, to);
		if (outer_ticks) {
			ring_arc(layer, cx, cy, rt, (int)(R * 0.05f) + 1, th->red, z0, z1);
			band_arc(layer, cx, cy, rb, (int)(R * 0.05f) + 1, th->red, z0, z1, caps && z0 <= a0, caps && z1 >= a1);
		} else if (band) {
			band_arc(layer, cx, cy, rb, bandw, th->red, z0, z1, caps && z0 <= a0, caps && z1 >= a1);
		} else {
			ring_arc(layer, cx, cy, rt, (int)(R * (g->tach ? 0.07f : 0.08f)) + 1, th->red, z0, z1);
		}
	}

	const int majors = g->tach ? (int)lroundf(g->hi - g->lo) : 4;
	const int minors = g->tach ? 5 : 2;
	lv_draw_line_dsc_t ld;
	lv_draw_line_dsc_init(&ld);
	for (int pass = th->glow ? 0 : 1; pass < 2; pass++) { /* pass 0: the halo, wider and faint */
		ld.color = HEX(outer_ticks ? th->tick : th->ink);
		ld.opa = pass ? LV_OPA_COVER : LV_OPA_30;
		for (int i = 0; i <= majors * minors; i++) {
			const bool major = i % minors == 0;
			const float deg = (float)g->start + (float)g->sweep * (float)i / (float)(majors * minors);
			if (outer_ticks) { /* red ticks over the red zone */
				const float v = g->lo + (g->hi - g->lo) * (float)i / (float)(majors * minors);
				const bool red = (!isnan(g->zone_hi) && v > g->zone_hi + 1e-3f) || (!isnan(g->zone_lo) && v < g->zone_lo - 1e-3f);
				ld.color = HEX(red ? th->red : th->tick);
			}
			const float r0 = rt - R * (major ? 0.13f : 0.06f);
			ld.width = (major ? (R >= 100 ? 4 : 3) : (R >= 100 ? 2 : 1)) + (pass ? 0 : 5);
			polar(cx, cy, r0, deg, &ld.p1.x, &ld.p1.y);
			polar(cx, cy, rt, deg, &ld.p2.x, &ld.p2.y);
			lv_draw_line(layer, &ld);
		}
	}
	/* numbers inside the major ticks */
	char buf[12];
	for (int i = 0; i <= majors; i++) {
		if (!g->tach && (i == 0 || i == majors)) continue; /* dials: the ends sit where the value is */
		const float deg = (float)g->start + (float)g->sweep * (float)i / (float)majors;
		lv_value_precise_t x, y;
		polar(cx, cy, rn, deg, &x, &y);
		scale_number(buf, sizeof(buf), g->lo + (g->hi - g->lo) * (float)i / (float)majors);
		if (th->glow) { /* a faint copy a pixel around: back-lit print */
			for (int k = 0; k < 4; k++) {
				paint_text_opa(layer, nf, HEX(num_ink), LV_OPA_20, buf, (float)x + (k & 1 ? 1.5f : -1.5f),
				               (float)y + (k & 2 ? 1.5f : -1.5f));
			}
		}
		paint_text(layer, nf, HEX(num_ink), buf, (float)x, (float)y);
	}
	if (g->tach) {
		/* fixed texts: the epicEFI name above the hub, 1/min, the gear window, km/h */
		/* inside the dark centre when there is a band */
		/* smaller on a full-size band (ticks outside): the centre left inside it is smaller */
		paint_text(layer, R >= 150 && !outer_ticks ? &font_racing_40 : &font_racing_28, HEX(th->inner), "epicEFI", cx,
		           cy - R * (outer_ticks ? 0.15f : band ? 0.20f : 0.25f));
		paint_text(layer, R >= 150 ? &lv_font_montserrat_20 : &lv_font_montserrat_14, HEX(th->dim), "1/min\nx1000",
		           cx - R * (band ? 0.18f : 0.26f), cy + R * (band ? 0.24f : 0.30f));
		lv_draw_rect_dsc_t gb;
		lv_draw_rect_dsc_init(&gb);
		gb.bg_color = HEX(0x000000);
		gb.radius = 4;
		gb.border_width = 2;
		gb.border_color = HEX(th->hub_ring);
		const float gs = R * 0.26f, gx = cx + R * 0.30f, gy = cy + R * 0.62f;
		lv_area_t ga = { (int32_t)(gx - gs / 2), (int32_t)(gy - gs / 2), (int32_t)(gx + gs / 2) - 1, (int32_t)(gy + gs / 2) - 1 };
		lv_draw_rect(layer, &gb, &ga);
		paint_text(layer, R >= 150 ? &lv_font_montserrat_16 : &lv_font_montserrat_14, HEX(th->dim), "km/h", cx + R * 0.62f,
		           cy + R * 0.40f);
	} else if (g->unit && g->unit[0]) { /* under the hub, above the value */
		paint_text(layer, R >= 72 ? &lv_font_montserrat_16 : &lv_font_montserrat_14, HEX(th->dim), g->unit, cx, cy + R * 0.27f);
	}
}

/* The still part of a dial: halo, red zones, ticks, numbers and fixed texts, around (cx, cy). */
static void gauge_paint(lv_layer_t* layer, const gauge_t* g, float cx, float cy) {
	const float R = (float)g->r;
	if (g->classic) {
		gauge_paint_classic(layer, g, cx, cy);
		return;
	}

	const lv_image_dsc_t* ring = ring_get(2 * g->r);
	if (ring) {
		lv_draw_image_dsc_t id;
		lv_draw_image_dsc_init(&id);
		id.src = ring;
		id.recolor = HEX(0xFFFFFF);
		id.recolor_opa = LV_OPA_COVER;
		lv_area_t ia = { (int32_t)(cx - R), (int32_t)(cy - R), (int32_t)(cx - R) + 2 * g->r - 1, (int32_t)(cy - R) + 2 * g->r - 1 };
		lv_draw_image(layer, &id, &ia);
	}
	gauge_zone(layer, g, cx, cy, g->lo, g->zone_lo, g->tach ? 7 : 4);
	gauge_zone(layer, g, cx, cy, g->zone_hi, g->hi, g->tach ? 7 : 4);

	/* ticks: TACH every 1000 rpm (major) and 200 (minor); DIAL 4 intervals of 5 */
	const int majors = g->tach ? (int)lroundf(g->hi - g->lo) : 4;
	const int minors = 5;
	lv_draw_line_dsc_t ld;
	lv_draw_line_dsc_init(&ld);
	ld.color = HEX(0xFFFFFF);
	for (int i = 0; i <= majors * minors; i++) {
		const bool major = i % minors == 0;
		if (!g->tach && !major) {
			continue; /* small dials: majors only, as on the original */
		}
		const float deg = (float)g->start + (float)g->sweep * (float)i / (float)(majors * minors);
		const float r1 = R * (g->tach ? 0.92f : 0.90f), r0 = r1 - R * (major ? (g->tach ? 0.10f : 0.12f) : 0.05f);
		ld.width = major ? (g->tach ? 4 : 3) : 2;
		polar(cx, cy, r0, deg, &ld.p1.x, &ld.p1.y);
		polar(cx, cy, r1, deg, &ld.p2.x, &ld.p2.y);
		lv_draw_line(layer, &ld);
	}
	if (g->tach) {
		lv_draw_label_dsc_t td;
		lv_draw_label_dsc_init(&td);
		td.font = R >= 150 ? &font_sharetech_40 : &font_sharetech_30;
		td.color = HEX(0xFFFFFF);
		td.align = LV_TEXT_ALIGN_CENTER;
		const int32_t fh = lv_font_get_line_height(td.font);
		char buf[4];
		for (int i = 0; i <= majors; i++) {
			const float deg = (float)g->start + (float)g->sweep * (float)i / (float)majors;
			lv_value_precise_t x, y;
			polar(cx, cy, R * 0.68f, deg, &x, &y);
			snprintf(buf, sizeof(buf), "%d", (int)g->lo + i);
			td.text = buf;
			td.text_local = 1;
			lv_area_t ta = { (int32_t)x - 30, (int32_t)y - fh / 2, (int32_t)x + 30, (int32_t)y + fh / 2 };
			lv_draw_label(layer, &td, &ta);
		}
		/* white rim and the gear box frame */
		lv_draw_arc_dsc_t rim;
		lv_draw_arc_dsc_init(&rim);
		rim.center.x = (int32_t)cx;
		rim.center.y = (int32_t)cy;
		rim.radius = (uint16_t)g->r;
		rim.width = 3;
		rim.start_angle = 0;
		rim.end_angle = 360;
		rim.color = HEX(0xFFFFFF);
		lv_draw_arc(layer, &rim);
		lv_draw_rect_dsc_t gb;
		lv_draw_rect_dsc_init(&gb);
		gb.bg_color = HEX(0x000000);
		gb.radius = 8;
		gb.border_width = 2;
		gb.border_color = HEX(0x3A3A3A);
		const float gs = R * 0.40f, gx = cx + R * 0.40f, gy = cy + R * 0.58f;
		lv_area_t ga = { (int32_t)(gx - gs / 2), (int32_t)(gy - gs / 2), (int32_t)(gx + gs / 2) - 1, (int32_t)(gy + gs / 2) - 1 };
		lv_draw_rect(layer, &gb, &ga);
		/* fixed texts: the epicEFI name, km/h under the speed, RPM x1000 */
		paint_text(layer, R >= 150 ? &font_racing_40 : &font_racing_28, C_TEXT, "epicEFI", cx, cy - R * 0.46f);
		const int32_t vh = lv_font_get_line_height(g->value_font);
		paint_text(layer, &font_sharetech_16, C_DARK_TITLE, "km/h", cx, cy - R * 0.04f + (float)vh / 2.0f + 4.0f);
		paint_text(layer, &font_sharetech_16, C_DARK_TITLE, "RPM\nx1000", cx + R * 0.56f, cy + R * 0.22f);
	} else if (g->unit && g->unit[0]) {
		const int32_t vh = lv_font_get_line_height(g->value_font);
		paint_text(layer, &font_sharetech_16, C_DARK_TITLE, g->unit, cx, cy - R * 0.04f + (float)vh / 2.0f + 4.0f);
	}
}

static void gauge_buf_free_cb(lv_event_t* e) {
	lv_draw_buf_t* buf = lv_event_get_user_data(e);
	if (buf) {
		lv_draw_buf_destroy(buf);
	}
}

/*
 * Paints the still part once into an RGB565 image: a needle move then redraws its box as a plain
 * image copy plus the needle, instead of blending the halo and drawing ticks and text again
 * (the gauges page ran at about 10 frames/s on the 5" S3, video 2026-12-05). Without memory for
 * the image the dial is not drawn (black disc, needle and value still work).
 */
static void gauge_bake(gauge_t* g) {
	const int d = 2 * g->r;
	if (!g->buf) {
		g->buf = lv_draw_buf_create((uint32_t)d, (uint32_t)d, LV_COLOR_FORMAT_RGB565, 0);
		if (!g->buf) {
			return;
		}
		lv_obj_add_event_cb(g->disc, gauge_buf_free_cb, LV_EVENT_DELETE, g->buf);
		lv_canvas_set_draw_buf(g->canvas, g->buf);
	}
	lv_canvas_fill_bg(g->canvas, C_BG, LV_OPA_COVER);
	lv_layer_t layer;
	lv_canvas_init_layer(g->canvas, &layer);
	gauge_paint(&layer, g, (float)g->r, (float)g->r);
	lv_canvas_finish_layer(g->canvas, &layer);
	lv_obj_invalidate(g->canvas);
}

/* Needle on the outer ring, from 45 % (TACH) / 56 % (DIAL) of the radius to the ticks: the hub stays readable. */
static void gauge_needle(gauge_t* g, float v) {
	const float deg = gauge_angle(g, v);
	const int16_t deci = (int16_t)lroundf(deg * 10.0f);
	if (abs(deci - g->needle_deci) < 5 && g->needle_deci != -32768) {
		return; /* under half a degree: not worth a redraw */
	}
	g->needle_deci = deci;
	const float c = (float)g->r; /* the disc has no border (the rim is an outline) */
	lv_value_precise_t x0, y0, x1, y1;
	if (g->classic) { /* from a short tail behind the pivot to the ticks */
		polar(c, c, -c * 0.14f, deg, &x0, &y0);
		polar(c, c, c * 0.80f, deg, &x1, &y1);
	} else {
		polar(c, c, c * (g->tach ? 0.45f : 0.56f), deg, &x0, &y0);
		polar(c, c, c * 0.93f, deg, &x1, &y1);
	}
	/* the line object only covers the needle: moving it redraws the old and new boxes, not the disc */
	const int32_t m = 4; /* half the line width and the rounded ends */
	const int32_t bx = (int32_t)(x0 < x1 ? x0 : x1) - m, by = (int32_t)(y0 < y1 ? y0 : y1) - m;
	const int32_t bw = (int32_t)(x0 < x1 ? x1 - x0 : x0 - x1) + 2 * m + 1, bh = (int32_t)(y0 < y1 ? y1 - y0 : y0 - y1) + 2 * m + 1;
	g->pts[0].x = x0 - bx;
	g->pts[0].y = y0 - by;
	g->pts[1].x = x1 - bx;
	g->pts[1].y = y1 - by;
	lv_obj_set_pos(g->needle, bx, by);
	lv_obj_set_size(g->needle, bw, bh);
	lv_line_set_points(g->needle, g->pts, 2);
}

static void flash_ring(gauge_t* g, bool on) {
	if ((g->border_cache != 0) != on) {
		g->border_cache = on;
		if (on) lv_obj_remove_flag(g->ring, LV_OBJ_FLAG_HIDDEN);
		else lv_obj_add_flag(g->ring, LV_OBJ_FLAG_HIDDEN);
	}
}

static lv_obj_t* gauge_disc(lv_obj_t* parent, gauge_t* g, int d) {
	g->r = (int16_t)(d / 2);
	g->classic = classic_on();
	g->disc = box(parent, C_BG, LV_RADIUS_CIRCLE);
	lv_obj_set_size(g->disc, 2 * g->r, 2 * g->r);
	lv_obj_set_style_pad_all(g->disc, 0, 0);
	lv_obj_set_style_border_width(g->disc, 0, 0);
	/* the image covers the whole square (black corners on the black page): no circle to fill */
	lv_obj_set_style_bg_opa(g->disc, LV_OPA_TRANSP, 0);

	g->canvas = lv_canvas_create(g->disc);
	lv_obj_set_pos(g->canvas, 0, 0);
	lv_obj_remove_flag(g->canvas, LV_OBJ_FLAG_CLICKABLE);
	g->needle = lv_line_create(g->disc);
	lv_obj_set_pos(g->needle, 0, 0);
	lv_obj_set_size(g->needle, 2 * g->r, 2 * g->r);
	lv_obj_set_style_line_color(g->needle, g->classic ? HEX(theme()->needle) : HEX(0xFFFFFF), 0);
	lv_obj_set_style_line_width(g->needle, g->tach ? 5 : 3, 0);
	lv_obj_set_style_line_rounded(g->needle, true, 0);
	g->cap = NULL;
	if (g->classic) { /* the hub covers the pivot (drawn over the needle) */
		const int cd = (int)(g->r * (g->tach ? 0.17f : 0.20f)) | 1;
		g->cap = box(g->disc, HEX(theme()->hub), LV_RADIUS_CIRCLE);
		lv_obj_set_size(g->cap, cd, cd);
		lv_obj_set_style_border_width(g->cap, g->r >= 100 ? 3 : 2, 0);
		lv_obj_set_style_border_color(g->cap, HEX(theme()->hub_ring), 0);
		lv_obj_center(g->cap);
		lv_obj_remove_flag(g->cap, LV_OBJ_FLAG_CLICKABLE);
	}
	/* red ring while flashing, above the image and the needle; hidden the rest of the time, so a
	   needle move does not redraw an anti-aliased circle */
	g->ring = box(g->disc, C_BG, LV_RADIUS_CIRCLE);
	lv_obj_set_style_bg_opa(g->ring, LV_OPA_TRANSP, 0);
	lv_obj_set_size(g->ring, 2 * g->r, 2 * g->r);
	lv_obj_set_pos(g->ring, 0, 0);
	lv_obj_set_style_border_width(g->ring, g->tach ? 4 : 3, 0);
	lv_obj_set_style_border_color(g->ring, C_RPM_SHIFT, 0);
	lv_obj_remove_flag(g->ring, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(g->ring, LV_OBJ_FLAG_HIDDEN);
	g->needle_deci = -32768;
	g->value_cache = g->border_cache = g->dot_cache = 0;
	g->dot_lit = -1;
	return g->disc;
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
	struct race_rpm* race;       /* ITEM_RPM in the race style (allocated, freed with the root) */
	struct slant_s* slant;       /* ITEM_GEAR in the race style: slanted gear */
	lv_obj_t *gear, *speed;      /* ITEM_GEAR, ITEM_TACH */
	gauge_t gauge;               /* ITEM_DIAL, ITEM_TACH */
	action_btn_t btn;            /* ITEM_BUTTON */
	lv_obj_t* status;            /* ITEM_STATUS label */
	uint16_t status_id;
	bool status_custom;          /* custom text replaces the indicator name */
	uint32_t st_bg_cache, st_fg_cache;
	lv_obj_t* led;               /* ITEM_VALUE: optional indicator dot */
	uint16_t led_id;
	int8_t led_on;               /* -1 unknown */
	uint32_t edit_cache;
} item_view_t;

typedef struct {
	lv_obj_t* page;
	item_view_t views[LAYOUT_MAX];
	int count;
	lv_obj_t* marks[GRID_COLS * GRID_ROWS];
} grid_page_t;

static grid_page_t s_grids[USER_PAGES];
static int s_gp; /* page being edited */

static layout_t* page_layout(int p) {
	return &settings()->pages[p];
}

/* event user data: page in bits 8+, item index in bits 0-7 */
#define ITEM_UD(p, i) ((void*)(uintptr_t)(((p) << 8) | (i)))

static void item_event_cb(lv_event_t* e);

/*
 * Race style rev counter: a row of vertical segments whose outline rises from the left, runs flat,
 * then closes in a wedge at the limiter; scale numbers (1000s) along the top of the outline, red
 * near the limiter; a base line marked RPM. Two rows or more add the rpm in big digits under it,
 * the speed in the top-left corner (left free by the low start of the outline) and, if tall
 * enough, 12 shift lights on top. Segments are plain objects: a rpm change only recolours the
 * few segments it crosses.
 */
/*
 * Slanted text (race style digits). LVGL's software renderer cannot skew (that needs
 * LV_DRAW_TRANSFORM_USE_MATRIX), so the text is drawn upright into an ARGB8888 buffer, then
 * scaled and sheared by hand into an RGB565 canvas, only when the text or its colour changes.
 */
typedef struct slant_s {
	lv_obj_t *src_canvas, *canvas;
	lv_draw_buf_t *src, *dst;
	const lv_font_t* font;
	float scale;
	uint32_t fg, bg; /* 0xRRGGBB */
	char text[12];
} slant_t;

static void slant_free_cb(lv_event_t* e) {
	slant_t* s = lv_event_get_user_data(e);
	if (s->src) lv_draw_buf_destroy(s->src);
	if (s->dst) lv_draw_buf_destroy(s->dst);
	lv_free(s);
}

/* `chars`: the widest text it will hold; w x h: the canvas, placed by the caller. NULL without memory. */
static slant_t* slant_create(lv_obj_t* parent, const lv_font_t* font, int chars, float scale, int w, int h, uint32_t bg) {
	slant_t* s = lv_malloc_zeroed(sizeof(*s));
	if (!s) return NULL;
	const int sw = lv_font_get_glyph_width(font, '8', 0) * chars + 8, sh = lv_font_get_line_height(font);
	s->src = lv_draw_buf_create((uint32_t)sw, (uint32_t)sh, LV_COLOR_FORMAT_ARGB8888, 0);
	s->dst = lv_draw_buf_create((uint32_t)w, (uint32_t)h, LV_COLOR_FORMAT_RGB565, 0);
	s->canvas = lv_canvas_create(parent);
	lv_obj_add_event_cb(s->canvas, slant_free_cb, LV_EVENT_DELETE, s);
	if (!s->src || !s->dst) {
		lv_obj_delete(s->canvas);
		return NULL;
	}
	s->src_canvas = lv_canvas_create(parent);
	lv_canvas_set_draw_buf(s->src_canvas, s->src);
	lv_obj_add_flag(s->src_canvas, LV_OBJ_FLAG_HIDDEN);
	lv_canvas_set_draw_buf(s->canvas, s->dst);
	lv_obj_remove_flag(s->canvas, LV_OBJ_FLAG_CLICKABLE);
	s->font = font;
	s->scale = scale;
	s->bg = bg;
	s->fg = 0xFFFFFFFF; /* not a colour: the first slant_set draws */
	return s;
}

static void slant_set(slant_t* s, const char* text, uint32_t fg) {
	if (s->fg == fg && strcmp(s->text, text) == 0) return;
	s->fg = fg;
	snprintf(s->text, sizeof(s->text), "%s", text);
	/* upright, white on transparent */
	lv_canvas_fill_bg(s->src_canvas, lv_color_black(), LV_OPA_TRANSP);
	lv_layer_t layer;
	lv_canvas_init_layer(s->src_canvas, &layer);
	const int sw = (int)s->src->header.w, sh = (int)s->src->header.h;
	lv_draw_label_dsc_t td;
	lv_draw_label_dsc_init(&td);
	td.font = s->font;
	td.color = lv_color_white();
	td.align = LV_TEXT_ALIGN_CENTER;
	td.text = s->text;
	td.text_local = 1;
	lv_area_t ta = { 0, 0, sw - 1, sh - 1 };
	lv_draw_label(&layer, &td, &ta);
	lv_canvas_finish_layer(s->src_canvas, &layer);
	/* scaled and sheared (top to the right) into the canvas, with bilinear filtering */
	const int w = (int)s->dst->header.w, h = (int)s->dst->header.h;
	const float k = 0.22f, inv = 1.0f / s->scale; /* about 12 degrees */
	const uint32_t f = fg, b = s->bg;
	const int fr = (int)(f >> 16 & 0xFF), fgc = (int)(f >> 8 & 0xFF), fb = (int)(f & 0xFF);
	const int br = (int)(b >> 16 & 0xFF), bgc = (int)(b >> 8 & 0xFF), bb = (int)(b & 0xFF);
	const uint8_t* src = s->src->data;
	const uint32_t sst = s->src->header.stride;
	for (int y = 0; y < h; y++) {
		uint16_t* out = (uint16_t*)(s->dst->data + (size_t)y * s->dst->header.stride);
		const float dy = (float)y - (float)h * 0.5f;
		const float syf = dy * inv + (float)sh * 0.5f - 0.5f;
		const int sy = (int)floorf(syf);
		const float ty = syf - (float)sy;
		for (int x = 0; x < w; x++) {
			const float sxf = ((float)x - (float)w * 0.5f + dy * k) * inv + (float)sw * 0.5f - 0.5f;
			const int sx = (int)floorf(sxf);
			const float tx = sxf - (float)sx;
			float a = 0;
			if (sx >= -1 && sx < sw && sy >= -1 && sy < sh) {
				float a00 = 0, a01 = 0, a10 = 0, a11 = 0;
				if (sy >= 0 && sx >= 0) a00 = src[(size_t)sy * sst + (size_t)sx * 4 + 3];
				if (sy >= 0 && sx + 1 < sw) a01 = src[(size_t)sy * sst + (size_t)(sx + 1) * 4 + 3];
				if (sy + 1 < sh && sx >= 0) a10 = src[(size_t)(sy + 1) * sst + (size_t)sx * 4 + 3];
				if (sy + 1 < sh && sx + 1 < sw) a11 = src[(size_t)(sy + 1) * sst + (size_t)(sx + 1) * 4 + 3];
				a = ((a00 * (1 - tx) + a01 * tx) * (1 - ty) + (a10 * (1 - tx) + a11 * tx) * ty) / 255.0f;
			}
			const int r = br + (int)((float)(fr - br) * a), g = bgc + (int)((float)(fgc - bgc) * a),
			          bl = bb + (int)((float)(fb - bb) * a);
			out[x] = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | bl >> 3);
		}
	}
	lv_obj_invalidate(s->canvas);
}

#define RACE_SEGS_MAX 48
#define RACE_SCALE_MAX 13
#define RACE_DOTS 12
typedef struct race_rpm {
	lv_obj_t* seg[RACE_SEGS_MAX];
	uint8_t seg_state[RACE_SEGS_MAX]; /* 0 unlit, 1 lit, 2 red, 0xFF unknown */
	lv_obj_t* num[RACE_SCALE_MAX];
	lv_obj_t* dots[RACE_DOTS];
	slant_t* digits;
	lv_obj_t* speed;
	int16_t nseg, ndots, dot_key, w, yb, area_h, nh;
	int32_t range; /* scale end, a multiple of 1000 rpm */
} race_rpm_t;

/* the outline at f (0..1 along the scale): bottom and top of the segment, as fractions of the height */
static void race_seg_span(float f, float* lo, float* hi) {
	*hi = fminf(1.0f, 0.18f + 0.82f * f / 0.36f);
	*lo = f > 0.86f ? (f - 0.86f) / 0.14f * 0.92f : 0.0f;
	if (*hi - *lo < 0.08f) *lo = *hi - 0.08f;
}

static void race_free_cb(lv_event_t* e) {
	lv_free(lv_event_get_user_data(e));
}

static void race_scale(race_rpm_t* r, int32_t range) {
	const int kmax = (int)(range / 1000);
	for (int k = 0; k < RACE_SCALE_MAX; k++) {
		lv_obj_t* n = r->num[k];
		if (k == 0 || k > kmax) { /* 0 is left out: the speed sits there */
			lv_obj_add_flag(n, LV_OBJ_FLAG_HIDDEN);
			continue;
		}
		char buf[4];
		snprintf(buf, sizeof(buf), "%d", k);
		lv_label_set_text(n, buf);
		lv_obj_set_style_text_color(n, (int32_t)k * 1000 > range - 2000 ? C_RACE_RED : C_RACE_TEXT, 0);
		float lo, hi;
		race_seg_span((float)k / (float)kmax, &lo, &hi);
		const int x = r->w * k / kmax, y = r->yb - (int)(hi * (float)r->area_h) - r->nh - 2;
		lv_obj_set_pos(n, x - (k == kmax ? 16 : 6), y);
		lv_obj_remove_flag(n, LV_OBJ_FLAG_HIDDEN);
	}
}

static bool build_rpm_race(lv_obj_t* parent, item_view_t* v, int w, int h, int gw, int gh) {
	race_rpm_t* r = lv_malloc_zeroed(sizeof(*r));
	if (!r) return false; /* the plain rev counter instead */
	v->root = box(parent, C_BG, 0);
	lv_obj_set_size(v->root, w, h);
	lv_obj_add_event_cb(v->root, race_free_cb, LV_EVENT_DELETE, r);
	v->race = r;
	const bool tall = gh >= 2;
	r->w = (int16_t)w;
	r->nh = (int16_t)lv_font_get_line_height(&font_sharetech_22);
	int top = 0;
	r->ndots = tall && h >= 160 ? RACE_DOTS : 0;
	if (r->ndots) {
		const int dd = 14, gap = (w - r->ndots * dd) / (r->ndots + 1);
		for (int i = 0; i < r->ndots; i++) {
			r->dots[i] = box(v->root, HEX(0x1A1A1A), LV_RADIUS_CIRCLE);
			lv_obj_set_size(r->dots[i], dd, dd);
			lv_obj_set_pos(r->dots[i], gap + i * (dd + gap), 2);
		}
		top = dd + 4;
	}
	r->dot_key = -1;
	const lv_font_t* df = h >= 230 ? &font_sharetech_80 : &font_sharetech_56;
	const int dh = tall ? lv_font_get_line_height(df) - 6 : 0;
	const int y0 = top + r->nh;                        /* top of the tallest segment */
	r->area_h = (int16_t)(h - y0 - (tall ? dh + 10 : 6));
	r->yb = (int16_t)(y0 + r->area_h);                 /* bottom of the segments */
	r->nseg = (int16_t)(w / 16 < 16 ? 16 : w / 16 > RACE_SEGS_MAX ? RACE_SEGS_MAX : w / 16);
	const float sw = (float)w / (float)r->nseg;
	for (int i = 0; i < r->nseg; i++) {
		float lo, hi;
		race_seg_span(((float)i + 0.5f) / (float)r->nseg, &lo, &hi);
		const int y1 = r->yb - (int)(lo * (float)r->area_h), y2 = r->yb - (int)(hi * (float)r->area_h);
		lv_obj_t* s = box(v->root, C_RACE_UNLIT, 0);
		lv_obj_set_pos(s, (int)((float)i * sw), y2);
		lv_obj_set_size(s, (int)sw - 3 < 2 ? 2 : (int)sw - 3, y1 - y2 < 3 ? 3 : y1 - y2);
		r->seg[i] = s;
		r->seg_state[i] = 0xFF;
	}
	/* base line under the segments, marked RPM */
	lv_obj_t* line = box(v->root, C_RACE_LINE, 0);
	lv_obj_set_size(line, w - w / 5, 2);
	lv_obj_set_pos(line, w / 5, r->yb + 3);
	lv_obj_t* rl = label(v->root, &font_sharetech_16, C_RACE_DIM, "RPM");
	lv_obj_set_style_bg_color(rl, C_BG, 0);
	lv_obj_set_style_bg_opa(rl, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_hor(rl, 5, 0);
	lv_obj_set_pos(rl, w * 62 / 100, r->yb + 4 - lv_font_get_line_height(&font_sharetech_16) / 2);
	for (int k = 0; k < RACE_SCALE_MAX; k++) r->num[k] = label(v->root, &font_sharetech_22, C_RACE_TEXT, "");
	r->range = 8000;
	race_scale(r, r->range);
	r->digits = NULL;
	r->speed = NULL;
	if (tall) {
		const int dw = lv_font_get_glyph_width(df, '8', 0) * 5 + 40;
		r->digits = slant_create(v->root, df, 5, 1.0f, dw, lv_font_get_line_height(df), 0x000000);
		if (r->digits) lv_obj_align(r->digits->canvas, LV_ALIGN_TOP_MID, 0, r->yb + 8);
		if (gw >= 3) { /* speed in the corner the outline leaves free */
			r->speed = label(v->root, &font_sharetech_40, C_RACE_TEXT, "--");
			lv_obj_set_pos(r->speed, 4, top);
			lv_obj_t* kmh = label(v->root, &font_sharetech_16, C_RACE_DIM, "km/h");
			lv_obj_set_pos(kmh, 6, top + lv_font_get_line_height(&font_sharetech_40) - 4);
		}
	}
	return true;
}

static void update_rpm_race(item_view_t* v, bool slow) {
	race_rpm_t* r = v->race;
	const klm_ecu_state_t* e = &s_snap.ecu;
	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	const float max_rpm = (isnan(e->rev_limit_rpm) || e->rev_limit_rpm < 1000) ? 8000 : e->rev_limit_rpm;
	int32_t range = (int32_t)ceilf(max_rpm / 1000.0f) * 1000;
	range = range < 3000 ? 3000 : range > 12000 ? 12000 : range;
	if (range != r->range) {
		r->range = range;
		race_scale(r, range);
	}
	const bool shift = e->shift_light || e->cut_active;
	int lit = (int)(rpm * (float)r->nseg / (float)range + 0.5f);
	lit = lit < 0 ? 0 : lit > r->nseg ? r->nseg : lit;
	const int red_from = (int)((max_rpm - 1500.0f) * (float)r->nseg / (float)range);
	for (int i = 0; i < r->nseg; i++) {
		/* shift light: the whole bar flashes red at 5 Hz */
		const uint8_t st = shift && FLASH_FAST ? 2 : i < lit ? (i >= red_from ? 2 : 1) : 0;
		if (st != r->seg_state[i]) {
			r->seg_state[i] = st;
			lv_obj_set_style_bg_color(r->seg[i], st == 2 ? C_RACE_RED : st == 1 ? C_RACE_FILL : C_RACE_UNLIT, 0);
		}
	}
	if (r->ndots) {
		/* 12 lights over the last 2000 rpm before the limiter: 4 green, 4 amber, 4 red */
		int dl = (int)((rpm - (max_rpm - 2000.0f)) / (2000.0f / (float)r->ndots));
		dl = dl < 0 ? 0 : dl > r->ndots ? r->ndots : dl;
		if (shift) dl = FLASH_FAST ? r->ndots : 0;
		const int key = dl | (shift ? 0x100 : 0);
		if (key != r->dot_key) {
			r->dot_key = (int16_t)key;
			for (int i = 0; i < r->ndots; i++) {
				const lv_color_t on = shift ? C_RPM_SHIFT : i < 4 ? HEX(0x1D9E75) : i < 8 ? HEX(0xEFB427) : C_RPM_SHIFT;
				lv_obj_set_style_bg_color(r->dots[i], i < dl ? on : HEX(0x1A1A1A), 0);
			}
		}
	}
	if (r->digits) {
		char buf[16];
		if (slow || !r->digits->text[0]) {
			fmt_value(buf, sizeof(buf), "%.0f", isnan(e->rpm) ? NAN : roundf(e->rpm / 10) * 10);
		} else {
			snprintf(buf, sizeof(buf), "%s", r->digits->text);
		}
		slant_set(r->digits, buf, shift && FLASH_FAST ? 0xE0281E : 0xF2F2F2);
	}
	if (r->speed && slow) {
		char buf[16];
		fmt_value(buf, sizeof(buf), "%.0f", e->speed_kph);
		set_text(r->speed, buf);
	}
}

/*
 * Rev counter tile, sized from its grid span (gw x gh cells), not from pixels: a 2-cell tile
 * with the 48 px font overlapped its "tr/min limite" text (photo 2026-12-04).
 */
static void build_rpm(lv_obj_t* parent, item_view_t* v, int w, int h, int gw, int gh) {
	if (race_on() && build_rpm_race(parent, v, w, h, gw, gh)) return;
	const lv_font_t* font = gh >= 2 ? &lv_font_montserrat_48
		: gw >= 4 ? &lv_font_montserrat_48
		: gw == 3 ? (BIG_CELLS ? &lv_font_montserrat_48 : &lv_font_montserrat_36)
		: (BIG_CELLS ? &lv_font_montserrat_36 : &lv_font_montserrat_28);
	v->rpm_show_limit = gw >= 3;
	v->root = box(parent, C_TILE, TILE_RADIUS);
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
	gloss_add(v->root, w, h, TILE_RADIUS, GLOSS_TILE);
}

static void build_gear(lv_obj_t* parent, item_view_t* v, int w, int h) {
	if (race_on()) { /* a big slanted gear in a grey square; the speed goes with the rev counter */
		v->root = box(parent, C_RACE_BOX, 0);
		lv_obj_set_size(v->root, w, h);
		/* slanted, and scaled up on a big tile (80 px is the largest font) */
		const lv_font_t* gf = h >= 110 ? &font_sharetech_80 : &font_sharetech_56;
		const float sc = h >= 150 ? (float)(h - 16) / (float)lv_font_get_line_height(gf) : 1.0f;
		v->slant = slant_create(v->root, gf, 1, sc, w, h, 0x2C2C2C);
		if (v->slant) {
			lv_obj_center(v->slant->canvas);
			slant_set(v->slant, "N", 0xF2F2F2);
		}
		v->gear = label(v->root, gf, C_RACE_TEXT, "N"); /* holds the text; shown only without memory */
		lv_obj_center(v->gear);
		if (v->slant) lv_obj_add_flag(v->gear, LV_OBJ_FLAG_HIDDEN);
		v->speed = label(v->root, &font_sharetech_16, C_RACE_DIM, "");
		lv_obj_add_flag(v->speed, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	v->root = box(parent, C_TILE, TILE_RADIUS);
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
	gloss_add(v->root, w, h, TILE_RADIUS, GLOSS_TILE);
}

static const lv_font_t* value_font(int gw, int gh) {
	if (dark_on()) {
		if (gh >= 2) return &font_sharetech_56;
		if (gw >= 2) return BIG_CELLS ? &font_sharetech_56 : &font_sharetech_40;
		return BIG_CELLS ? &font_sharetech_40 : &font_sharetech_30;
	}
	if (gh >= 2) return &lv_font_montserrat_48;
	if (gw >= 2) return BIG_CELLS ? &lv_font_montserrat_48 : &lv_font_montserrat_36;
	return BIG_CELLS ? &lv_font_montserrat_36 : &lv_font_montserrat_28;
}

/* On/off indicator; colours and text come from update_status(). */
static void build_status(lv_obj_t* parent, item_view_t* v, const layout_item_t* it, int w, int h) {
	v->root = box(parent, C_PILL, h < 90 ? 18 : TILE_RADIUS);
	lv_obj_set_size(v->root, w, h);
	const lv_font_t* font = it->h >= 2 ? &lv_font_montserrat_28 : (it->w >= 2 ? &lv_font_montserrat_20 : &lv_font_montserrat_16);
	v->status = label(v->root, font, C_SUBTLE, "");
	lv_obj_set_width(v->status, w - 12);
	lv_obj_set_style_text_align(v->status, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(v->status, LV_LABEL_LONG_WRAP);
	lv_obj_center(v->status);
	gloss_add(v->root, w, h, h < 90 ? 18 : TILE_RADIUS, GLOSS_BUTTON);
	v->status_id = it->id;
	v->status_custom = it->label[0] != 0;
	if (v->status_custom) {
		lv_label_set_text(v->status, it->label);
	}
}

static void update_status(item_view_t* v) {
	const indicator_t* ind = indicator_get(v->status_id);
	char text[24];
	const bool on = indicator_state(ind, &s_snap.ecu, text, sizeof(text)) == 1 && s_snap.ecu_link_ok;
	if (!v->status_custom) {
		set_text(v->status, text);
	}
	set_bg(v->root, &v->st_bg_cache, on && ind ? HEX(ind->on_bg) : C_PILL, 0);
	set_fg(v->status, &v->st_fg_cache, on && ind ? HEX(ind->on_fg) : C_SUBTLE);
}

/* Indicator dot in a value tile's top-right corner; the unit moves left to make room. */
static void build_led(item_view_t* v, const layout_item_t* it) {
	const int d = it->h >= 2 ? 18 : 14;
	v->led = box(v->tile.box, HEX(0x2A2F35), d / 2);
	lv_obj_set_size(v->led, d, d);
	lv_obj_set_style_border_width(v->led, 1, 0);
	lv_obj_set_style_border_color(v->led, HEX(0x3A4048), 0);
	lv_obj_set_style_outline_width(v->led, 3, 0); /* halo when lit */
	lv_obj_set_style_outline_opa(v->led, LV_OPA_TRANSP, 0);
	lv_obj_align(v->led, LV_ALIGN_TOP_RIGHT, 0, 1);
	lv_obj_align(v->tile.unit, LV_ALIGN_TOP_RIGHT, -(d + 6), 0);
	v->led_id = it->led;
	v->led_on = -1;
}

static void update_led(item_view_t* v) {
	const indicator_t* ind = indicator_get(v->led_id);
	char text[24];
	const int on = ind && s_snap.ecu_link_ok && indicator_state(ind, &s_snap.ecu, text, sizeof(text)) == 1;
	if (on == v->led_on) {
		return;
	}
	v->led_on = (int8_t)on;
	const lv_color_t c = on ? HEX(ind->on_fg) : HEX(0x2A2F35);
	lv_obj_set_style_bg_color(v->led, c, 0);
	lv_obj_set_style_border_color(v->led, on ? c : HEX(0x3A4048), 0);
	lv_obj_set_style_outline_color(v->led, c, 0);
	lv_obj_set_style_outline_opa(v->led, on ? LV_OPA_40 : LV_OPA_TRANSP, 0);
}


/* DIAL: one channel, its range, red zones from the item's alarms, title and value in the hub. */
static void build_dial(lv_obj_t* parent, item_view_t* v, const layout_item_t* it, int w, int h) {
	gauge_t* g = &v->gauge;
	memset(g, 0, sizeof(*g));
	g->channel = (uint8_t)it->id;
	const channel_t* c = channel_get(g->channel);
	g->lo = c->min;
	g->hi = c->max;
	g->alarm_lo = it->alarm_lo;
	g->alarm_hi = it->alarm_hi;
	g->zone_lo = isnan(it->alarm_lo) ? NAN : channel_to_display(g->channel, it->alarm_lo);
	g->zone_hi = isnan(it->alarm_hi) ? NAN : channel_to_display(g->channel, it->alarm_hi);
	g->start = 120; /* gap at the bottom, as on the original */
	g->sweep = 300;
	v->root = box(parent, C_BG, 0);
	lv_obj_set_size(v->root, w, h);
	lv_obj_set_style_bg_opa(v->root, LV_OPA_TRANSP, 0);
	/* a tall cell (1 x 2) puts the title under the disc, a square one inside, in the gap at the bottom */
	const lv_font_t* tf = w >= 150 ? &font_sharetech_22 : &font_sharetech_16;
	const int th = lv_font_get_line_height(tf);
	const bool below = h - (w - 2) >= th + 6;
	const int d = below ? w - 2 : (w < h ? w : h) - 2;
	lv_obj_t* disc = gauge_disc(v->root, g, d);
	if (below) {
		lv_obj_align(disc, LV_ALIGN_TOP_MID, 0, (h - d - th - 4) / 2);
	} else {
		lv_obj_center(disc);
	}
	const int R = g->r;
	const lv_font_t* vf = g->classic ? (R >= 72 ? &font_sharetech_30 : &font_sharetech_22)
	                    : R >= 72 ? &font_sharetech_40 : R >= 52 ? &font_sharetech_30 : &font_sharetech_22;
	g->value = label(disc, vf, face_text(g), "--");
	/* classic: the value under the hub, where the needle never goes (the gap is at the bottom) */
	lv_obj_align(g->value, LV_ALIGN_CENTER, 0, g->classic ? (int32_t)(R * (below ? 0.52f : 0.48f)) : -(int32_t)(R * 0.04f));
	/* unit under the value (painted with the dial), title alone in the gap at the bottom */
	g->unit = strcmp(c->unit, "C") == 0 ? "\xC2\xB0" "C" : c->unit;
	g->value_font = vf;
	/* classic, title inside: a smaller line low in the gap, between the bezel and the value */
	const lv_font_t* tfi = g->classic && !below ? &font_sharetech_16 : tf;
	const int thi = lv_font_get_line_height(tfi);
	g->title = label(below ? v->root : disc, tfi, g->classic ? HEX(theme()->title) : C_DARK_TITLE, it->label[0] ? it->label : c->name);
	lv_obj_set_size(g->title, below ? w : (int32_t)(R * (g->classic ? 1.1f : 1.0f)), below ? th : thi);
	lv_obj_set_style_text_align(g->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(g->title, LV_LABEL_LONG_DOT);
	if (below) {
		lv_obj_align_to(g->title, disc, LV_ALIGN_OUT_BOTTOM_MID, 0, 4);
	} else {
		lv_obj_align(g->title, LV_ALIGN_CENTER, 0, (int32_t)(R * (g->classic ? 0.76f : 0.70f)));
	}
	if (g->cap) lv_obj_move_foreground(g->cap);
	gauge_bake(g);
}

static void update_dial(item_view_t* v, bool slow) {
	gauge_t* g = &v->gauge;
	const float vb = channel_base(g->channel)->get(&s_snap.ecu);
	const float val = channel_to_display(g->channel, vb);
	gauge_needle(g, val);
	if (!slow) {
		return;
	}
	char buf[24];
	fmt_value(buf, sizeof(buf), channel_get(g->channel)->fmt, val);
	set_text(g->value, buf);
	tile_t probe = { .channel = g->channel, .alarm_lo = g->alarm_lo, .alarm_hi = g->alarm_hi };
	const bool alarm = tile_alarm(&probe, vb);
	set_fg(g->value, &g->value_cache, alarm ? (FLASH_SLOW ? HEX(0xFF3B30) : face_text(g))
		: (isnan(val) || !s_snap.ecu_link_ok ? C_SUBTLE : face_text(g)));
	flash_ring(g, alarm && FLASH_SLOW);
}

static void tach_range(gauge_t* g, float limit) {
	const int32_t lim = (isnan(limit) || limit < 1000) ? 7000 : (int32_t)limit;
	int k = (lim + 999) / 1000 + 1; /* one thousand above the limiter */
	k = k < 6 ? 6 : (k > 12 ? 12 : k);
	if (lim == g->rpm_limit && k * 1000 == g->rpm_max) {
		return;
	}
	g->rpm_limit = lim;
	g->rpm_max = k * 1000;
	g->lo = 0;
	g->hi = (float)k;
	g->zone_hi = (float)lim / 1000.0f;
	g->needle_deci = -32768;
	if (g->canvas && g->value_font) {
		gauge_bake(g); /* new scale: repaint the numbers and the red zone */
	}
}

static void build_tach(lv_obj_t* parent, item_view_t* v, const layout_item_t* it, int w, int h) {
	gauge_t* g = &v->gauge;
	memset(g, 0, sizeof(*g));
	g->tach = true;
	g->zone_lo = NAN;
	g->start = 90; /* 0 at 6 o'clock, clockwise to 3 o'clock, as on the original */
	g->sweep = 270;
	v->root = box(parent, C_BG, 0);
	lv_obj_set_size(v->root, w, h);
	lv_obj_set_style_bg_opa(v->root, LV_OPA_TRANSP, 0);
	const int d = (w < h ? w : h) - 2;
	lv_obj_t* disc = gauge_disc(v->root, g, d);
	const int spare = h - d; /* tall tiles: shift lights above (unless turned off), digital rpm below */
	const bool leds = it->led != TACH_NO_LEDS;
	const int top = leds && spare >= 70 ? 34 : 0;
	lv_obj_align(disc, LV_ALIGN_TOP_MID, 0, top + (spare - top - (spare >= 70 ? 34 : 0)) / 2);
	const int R = g->r;
	/* the epicEFI name, km/h and RPM x1000 are painted with the dial (gauge_paint) */
	g->value_font = g->classic ? (R >= 150 ? &font_sharetech_40 : &font_sharetech_30)
	                           : R >= 150 ? &font_sharetech_80 : &font_sharetech_56;
	g->value = label(disc, g->value_font, face_text(g), "--");
	g->gear_box = box(disc, HEX(0x000000), 8); /* frame painted with the dial: only holds the digit */
	lv_obj_set_style_bg_opa(g->gear_box, LV_OPA_TRANSP, 0);
	if (g->classic) {
		/* speed and gear in the bottom-right quarter, which the needle never sweeps */
		lv_obj_set_style_text_align(g->value, LV_TEXT_ALIGN_RIGHT, 0);
		lv_obj_align(g->value, LV_ALIGN_CENTER, (int32_t)(R * 0.34f), (int32_t)(R * 0.22f));
		lv_obj_set_size(g->gear_box, (int32_t)(R * 0.26f), (int32_t)(R * 0.26f));
		lv_obj_align(g->gear_box, LV_ALIGN_CENTER, (int32_t)(R * 0.30f), (int32_t)(R * 0.62f));
		v->gear = label(g->gear_box, R >= 150 ? &font_sharetech_40 : &font_sharetech_30, face_text(g), "N");
	} else {
		lv_obj_align(g->value, LV_ALIGN_CENTER, 0, -(int32_t)(R * 0.04f));
		lv_obj_set_size(g->gear_box, (int32_t)(R * 0.40f), (int32_t)(R * 0.40f));
		lv_obj_align(g->gear_box, LV_ALIGN_CENTER, (int32_t)(R * 0.40f), (int32_t)(R * 0.58f));
		v->gear = label(g->gear_box, R >= 150 ? &font_sharetech_56 : &font_sharetech_40, C_TEXT, "N");
	}
	lv_obj_center(v->gear);
	if (g->cap) lv_obj_move_foreground(g->cap);
	g->ndots = 0;
	if (top) {
		const int n = 10, dd = 22, gap = (w - n * dd) / (n + 1);
		for (int i = 0; i < n; i++) {
			lv_obj_t* dot = box(v->root, HEX(0x1A1A1A), LV_RADIUS_CIRCLE);
			lv_obj_set_size(dot, dd, dd);
			lv_obj_set_pos(dot, gap + i * (dd + gap), 4);
			g->dots[g->ndots++] = dot;
		}
	}
	g->rpm_text = NULL;
	if (spare >= 70) {
		g->rpm_text = label(v->root, &font_sharetech_30, g->classic ? HEX(theme()->dim) : C_DARK_TITLE, "");
		lv_obj_align(g->rpm_text, LV_ALIGN_BOTTOM_MID, 0, 0);
	}
	tach_range(g, NAN);
}

static const char* gear_text(int8_t gear);

static void update_tach(item_view_t* v, bool slow) {
	gauge_t* g = &v->gauge;
	const klm_ecu_state_t* e = &s_snap.ecu;
	tach_range(g, e->rev_limit_rpm);
	const float rpm = isnan(e->rpm) ? 0 : e->rpm;
	gauge_needle(g, rpm / 1000.0f);
	const bool shift = e->shift_light || e->cut_active;
	/* rim and shift lights flash red at 5 Hz at the shift point / limiter */
	flash_ring(g, shift && FLASH_FAST);
	if (g->ndots) {
		/* 10 lights over the last 2000 rpm before the limiter: 4 green, 3 amber, 3 red */
		int lit = (int)((rpm - (float)(g->rpm_limit - 2000)) / 200.0f);
		lit = lit < 0 ? 0 : (lit > g->ndots ? g->ndots : lit);
		if (shift) lit = FLASH_FAST ? g->ndots : 0;
		const uint32_t key = (uint32_t)lit | (shift ? 0x100u : 0u);
		if (key != g->dot_cache || g->dot_lit < 0) {
			g->dot_cache = key;
			g->dot_lit = (int8_t)lit;
			for (int i = 0; i < g->ndots; i++) {
				const lv_color_t on = shift ? C_RPM_SHIFT : i < 4 ? HEX(0x1D9E75) : i < 7 ? HEX(0xEF9F27) : C_RPM_SHIFT;
				lv_obj_set_style_bg_color(g->dots[i], i < lit ? on : HEX(0x1A1A1A), 0);
			}
		}
	}
	if (!slow) {
		return;
	}
	char buf[16];
	fmt_value(buf, sizeof(buf), "%.0f", e->speed_kph);
	set_text(g->value, buf);
	set_fg(g->value, &g->value_cache, isnan(e->speed_kph) || !s_snap.ecu_link_ok ? C_SUBTLE : face_text(g));
	set_text(v->gear, gear_text(e->gear));
	if (g->rpm_text) {
		fmt_value(buf, sizeof(buf), "%.0f", isnan(e->rpm) ? NAN : roundf(e->rpm / 10) * 10);
		char line[32];
		snprintf(line, sizeof(line), "%s tr/min", buf);
		set_text(g->rpm_text, line);
	}
}

static void update_grid(int p, bool slow);

static void rebuild_grid(int p) {
	grid_page_t* g = &s_grids[p];
	for (int i = 0; i < g->count; i++) {
		lv_obj_delete(g->views[i].root);
	}
	memset(g->views, 0, sizeof(g->views));
	g->count = 0;

	const bool editing = s_editing && p == s_gp;
	const layout_t* l = page_layout(p);
	for (int i = 0; i < l->count; i++) {
		const layout_item_t* it = &l->items[i];
		item_view_t* v = &g->views[g->count++];
		v->type = it->type;
		const int w = span_px_w(it->w), h = span_px_h(it->h);
		switch (it->type) {
		case ITEM_RPM:
			build_rpm(g->page, v, w, h, it->w, it->h);
			break;
		case ITEM_GEAR:
			build_gear(g->page, v, w, h);
			break;
		case ITEM_STATUS:
			build_status(g->page, v, it, w, h);
			break;
		case ITEM_DIAL:
			build_dial(g->page, v, it, w, h);
			break;
		case ITEM_TACH:
			build_tach(g->page, v, it, w, h);
			break;
		case ITEM_BUTTON:
			action_btn_create(&v->btn, g->page, w, h, it->h >= 2 || it->w >= 2);
			action_btn_bind(&v->btn, it->id, it->label);
			v->root = v->btn.obj;
			break;
		default:
			v->tile = tile_create(g->page, w, h, value_font(it->w, it->h));
			tile_bind(&v->tile, (uint8_t)it->id, it->alarm_lo, it->alarm_hi);
			if (it->label[0]) {
				lv_label_set_text(v->tile.title, it->label);
			}
			if (race_on()) {
				tile_race_layout(&v->tile, w, h);
			} else if (dark_on()) {
				tile_dark_layout(&v->tile, BIG_CELLS || it->h >= 2);
			}
			v->root = v->tile.box;
			if (indicator_get(it->led)) {
				build_led(v, it);
			}
			break;
		}
		lv_obj_set_pos(v->root, cell_px_x(it->x), cell_px_y(it->y));
		lv_obj_add_flag(v->root, LV_OBJ_FLAG_CLICKABLE);
		make_children_passive(v->root);
		static const lv_event_code_t codes[] = {
			LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_LONG_PRESSED,
		};
		for (size_t k = 0; k < sizeof(codes) / sizeof(codes[0]); k++) {
			lv_obj_add_event_cb(v->root, item_event_cb, codes[k], ITEM_UD(p, i));
		}
		if (editing) {
			lv_obj_set_style_outline_width(v->root, 2, 0);
			lv_obj_set_style_outline_color(v->root, C_EDIT, 0);
			lv_obj_set_style_outline_pad(v->root, 1, 0);
		}
	}
	/* fresh tiles show "--" until the next refresh: fill them now */
	update_grid(p, true);
}

static void rebuild_all_grids(void) {
	for (int p = 0; p < USER_PAGES; p++) {
		rebuild_grid(p);
	}
}

/* user data: page */
static void rebuild_async(void* ud) {
	rebuild_grid((int)(uintptr_t)ud);
}

/* Long press on an empty spot of a page: edit mode, so an empty page can be filled. */
static void page_long_cb(lv_event_t* e) {
	if (!s_editing && lv_event_get_target(e) == lv_event_get_current_target(e)) {
		enter_edit();
	}
}

static void create_grid(int p, lv_obj_t* page) {
	grid_page_t* g = &s_grids[p];
	g->page = page;
	lv_obj_add_flag(page, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(page, page_long_cb, LV_EVENT_LONG_PRESSED, NULL);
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
			g->marks[y * GRID_COLS + x] = m;
		}
	}
	rebuild_grid(p);
}

static const char* gear_text(int8_t gear) {
	static char buf[4];
	if (gear < 0) return "R";
	if (gear == 0) return "N";
	snprintf(buf, sizeof(buf), "%d", gear);
	return buf;
}

static void update_rpm(item_view_t* v, bool slow) {
	if (v->race) {
		update_rpm_race(v, slow);
		return;
	}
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
			snprintf(buf, sizeof(buf), T("tr/min   limite %d"), (int)max_rpm);
			set_text(v->rpm_limit, buf);
		}
	}
}

static void update_grid(int p, bool slow) {
	const klm_ecu_state_t* e = &s_snap.ecu;
	grid_page_t* g = &s_grids[p];
	for (int i = 0; i < g->count; i++) {
		item_view_t* v = &g->views[i];
		if (v->type == ITEM_RPM) {
			update_rpm(v, slow);
			continue;
		}
		if (v->type == ITEM_TACH) {
			update_tach(v, slow);
			continue;
		}
		if (v->type == ITEM_DIAL) {
			update_dial(v, slow);
			continue;
		}
		if (!slow) {
			continue;
		}
		switch (v->type) {
		case ITEM_GEAR: {
			char buf[16];
			set_text(v->gear, gear_text(e->gear));
			if (v->slant) slant_set(v->slant, gear_text(e->gear), 0xF2F2F2);
			fmt_value(buf, sizeof(buf), "%.0f", e->speed_kph);
			set_text(v->speed, buf);
			break;
		}
		case ITEM_BUTTON:
			action_btn_update(&v->btn);
			break;
		case ITEM_STATUS:
			update_status(v);
			break;
		default:
			tile_update(&v->tile, false);
			if (v->led) {
				update_led(v);
			}
			break;
		}
	}
}

/* ------------------------------------------------------------------ item / bar panel (edit mode) */

static int s_panel_index;  /* layout item, or -1 for a bar slot */
static int s_panel_slot;   /* bar slot when s_panel_index == -1 */
static layout_item_t s_panel_item;
static lv_obj_t *s_panel_name, *s_panel_text, *s_panel_size, *s_panel_lo, *s_panel_hi, *s_panel_msg;
static lv_obj_t *s_panel_left, *s_panel_led, *s_panel_led_btn;
static bool s_panel_led_mode; /* value tile: the left list picks the corner dot instead of the value */
static lv_obj_t *s_kb_layer, *s_kb_ta;

static const char* panel_default_name(void) {
	const layout_item_t* it = &s_panel_item;
	switch (it->type) {
	case ITEM_VALUE:
	case ITEM_DIAL: return channel_get((uint8_t)it->id)->name;
	case ITEM_TACH: return it->led == TACH_NO_LEDS ? "Compte-tours rond sans LED" : "Compte-tours rond";
	case ITEM_BUTTON: {
		const action_t* a = action_get(it->id);
		return a ? a->name : "-- vide --";
	}
	case ITEM_STATUS: {
		const indicator_t* ind = indicator_get(it->id);
		return ind ? ind->name : "--";
	}
	case ITEM_RPM: return "Compte-tours";
	default: return "Rapport + vitesse";
	}
}

static void panel_refresh(void) {
	char buf[64];
	const layout_item_t* it = &s_panel_item;
	lv_label_set_text(s_panel_name, T(panel_default_name()));
	if (it->type == ITEM_VALUE || it->type == ITEM_DIAL) {
		const channel_t* c = channel_get((uint8_t)it->id);
		lv_obj_set_style_text_color(s_panel_name, HEX(CAT[c->cat].title), 0);
		fmt_value(buf, sizeof(buf), c->fmt, channel_to_display((uint8_t)it->id, it->alarm_hi));
		lv_label_set_text(s_panel_hi, isnan(it->alarm_hi) ? "off" : buf);
		fmt_value(buf, sizeof(buf), c->fmt, channel_to_display((uint8_t)it->id, it->alarm_lo));
		lv_label_set_text(s_panel_lo, isnan(it->alarm_lo) ? "off" : buf);
	}
	if (s_panel_text) {
		snprintf(buf, sizeof(buf), T("Texte : %s"), it->label[0] ? it->label : "(auto)");
		lv_label_set_text(s_panel_text, buf);
	}
	if (s_panel_size) {
		snprintf(buf, sizeof(buf), "%u x %u", it->w, it->h);
		lv_label_set_text(s_panel_size, buf);
	}
	if (s_panel_led && it->type == ITEM_TACH) {
		lv_label_set_text(s_panel_led, T(it->led == TACH_NO_LEDS ? "LED de shift : non" : "LED de shift : oui"));
		lv_label_set_text(lv_obj_get_child(s_panel_led_btn, 0), T(it->led == TACH_NO_LEDS ? "Afficher" : "Masquer"));
	} else if (s_panel_led) {
		const indicator_t* ind = indicator_get(it->led);
		snprintf(buf, sizeof(buf), T("Voyant : %s"), T(ind ? ind->name : "aucun"));
		lv_label_set_text(s_panel_led, buf);
		lv_label_set_text(lv_obj_get_child(s_panel_led_btn, 0), T(s_panel_led_mode ? "Valeur" : "Voyant"));
	}
}

static void panel_chooser_changed(void) {
	if (s_panel_item.type == ITEM_VALUE || s_panel_item.type == ITEM_DIAL) {
		const channel_t* c = channel_get((uint8_t)s_ch.selected);
		s_panel_item.id = s_ch.selected;
		s_panel_item.alarm_lo = c->alarm_lo;
		s_panel_item.alarm_hi = c->alarm_hi;
	} else {
		s_panel_item.id = s_ch.selected;
	}
	panel_refresh();
}

static void panel_led_changed(void) {
	s_panel_item.led = (uint8_t)s_ch.selected;
	panel_refresh();
}

/* Left list: the value, or (value tiles) the indicator shown as a dot in the corner. */
static void panel_left_fill(void) {
	lv_obj_clean(s_panel_left);
	const int h = BOARD_LCD_V_RES - 20 - 28;
	if (s_panel_led_mode) {
		chooser_create(s_panel_left, PANEL_LEFT_W, h, CHOOSE_STATUS, s_panel_item.led, panel_led_changed, true);
		return;
	}
	const uint8_t kind = s_panel_item.type == ITEM_BUTTON ? CHOOSE_ACTION
		: s_panel_item.type == ITEM_STATUS ? CHOOSE_STATUS : CHOOSE_VALUE;
	chooser_create(s_panel_left, PANEL_LEFT_W, h, kind, s_panel_item.id, panel_chooser_changed, false);
}

static void panel_tach_leds_cb(lv_event_t* e) {
	(void)e;
	s_panel_item.led = s_panel_item.led == TACH_NO_LEDS ? 0 : TACH_NO_LEDS;
	panel_refresh();
}

static void panel_led_mode_cb(lv_event_t* e) {
	(void)e;
	s_panel_led_mode = !s_panel_led_mode;
	panel_left_fill();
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
		lv_label_set_text(s_panel_msg, T("Taille minimale"));
		return;
	}
	if (!layout_fits(page_layout(s_gp), s_panel_index, s_panel_item.x, s_panel_item.y, w, h)) {
		lv_label_set_text(s_panel_msg, T("Pas de place : deplace d'abord la tuile"));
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

/* ---- on-screen keyboard (custom tile text, page names) */

/* text: the typed text, or NULL for the "Auto" button */
static void (*s_kb_done)(const char* text);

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
		char text[LAYOUT_LABEL_LEN];
		snprintf(text, sizeof(text), "%s", lv_textarea_get_text(s_kb_ta));
		kb_close();
		if (s_kb_done) s_kb_done(text);
	} else if (code == LV_EVENT_CANCEL) {
		kb_close();
	}
}

static void kb_clear_cb(lv_event_t* e) {
	(void)e;
	kb_close();
	if (s_kb_done) s_kb_done(NULL);
}

static void kb_open(const char* title, const char* initial, int max_len, const char* clear_text, void (*done)(const char* text)) {
	kb_close();
	s_kb_done = done;
	s_kb_layer = box(lv_layer_top(), C_BG, 0);
	lv_obj_set_size(s_kb_layer, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
	lv_obj_add_flag(s_kb_layer, LV_OBJ_FLAG_CLICKABLE);

	lv_obj_t* t = label(s_kb_layer, &lv_font_montserrat_16, C_DIM, title);
	lv_obj_align(t, LV_ALIGN_TOP_LEFT, 20, 14);
	s_kb_ta = lv_textarea_create(s_kb_layer);
	lv_obj_set_size(s_kb_ta, 520, 60);
	lv_obj_align(s_kb_ta, LV_ALIGN_TOP_LEFT, 20, 44);
	lv_textarea_set_one_line(s_kb_ta, true);
	lv_textarea_set_max_length(s_kb_ta, (uint32_t)max_len);
	lv_obj_set_style_text_font(s_kb_ta, &lv_font_montserrat_28, 0);
	lv_textarea_set_text(s_kb_ta, initial);
	lv_obj_t* clear = pill_button(s_kb_layer, clear_text, 200, 56, C_PILL);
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

static void panel_text_done(const char* text) {
	snprintf(s_panel_item.label, sizeof(s_panel_item.label), "%s", text ? text : "");
	panel_refresh();
}

static void panel_text_cb(lv_event_t* e) {
	(void)e;
	kb_open("Texte affiche (11 caracteres max, vide = automatique)",
		s_panel_item.label[0] ? s_panel_item.label : T(panel_default_name()), LAYOUT_LABEL_LEN - 1, "Auto", panel_text_done);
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
	if (s_panel_index < page_layout(s_gp)->count) {
		page_layout(s_gp)->items[s_panel_index] = s_panel_item;
		settings_save(st);
	}
	modal_close();
	rebuild_grid(s_gp);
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
	layout_remove(page_layout(s_gp), s_panel_index);
	settings_save(settings());
	modal_close();
	rebuild_grid(s_gp);
}

static lv_obj_t* small_row(lv_obj_t* parent, const char* title) {
	lv_obj_t* r = row(parent, 300, 40, 6);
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
	s_panel_left = s_panel_led = s_panel_led_btn = NULL;
	s_panel_led_mode = false;

	const bool choose = s_panel_item.type == ITEM_VALUE || s_panel_item.type == ITEM_DIAL
		|| s_panel_item.type == ITEM_BUTTON || s_panel_item.type == ITEM_STATUS;
	if (choose) {
		lv_obj_t* left = lv_obj_create(panel);
		lv_obj_set_size(left, PANEL_LEFT_W, inner_h);
		lv_obj_align(left, LV_ALIGN_TOP_LEFT, 0, 0);
		lv_obj_set_style_bg_opa(left, LV_OPA_TRANSP, 0);
		lv_obj_set_style_border_width(left, 0, 0);
		lv_obj_set_style_pad_all(left, 0, 0);
		lv_obj_remove_flag(left, LV_OBJ_FLAG_SCROLLABLE);
		s_panel_left = left;
		panel_left_fill();
	}

	lv_obj_t* right = lv_obj_create(panel);
	lv_obj_set_size(right, PANEL_RIGHT_W, inner_h);
	lv_obj_align(right, LV_ALIGN_TOP_RIGHT, 0, 0);
	lv_obj_set_style_bg_opa(right, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(right, 0, 0);
	lv_obj_set_style_pad_all(right, 0, 0);
	lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_gap(right, 4, 0);
	lv_obj_remove_flag(right, LV_OBJ_FLAG_SCROLLABLE);

	label(right, &lv_font_montserrat_14, C_DIM, title);
	s_panel_name = label(right, &lv_font_montserrat_20, C_TEXT, "");
	lv_obj_set_width(s_panel_name, 300);
	lv_label_set_long_mode(s_panel_name, LV_LABEL_LONG_DOT);

	/* the rev counter and the gear tile have no title to replace */
	s_panel_text = NULL;
	if (choose) {
		lv_obj_t* tr = row(right, 300, 44, 6);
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
		/* corner dot: "Voyant" switches the left list to the indicators, "Valeur" back */
		lv_obj_t* lr = row(right, 300, 44, 6);
		lv_obj_set_flex_flow(lr, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(lr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		s_panel_led = label(lr, &lv_font_montserrat_16, C_TEXT, "");
		lv_obj_set_width(s_panel_led, 180);
		lv_label_set_long_mode(s_panel_led, LV_LABEL_LONG_DOT);
		s_panel_led_btn = pill_button(lr, "Voyant", 110, 42, HEX(0x042C53));
		lv_obj_add_event_cb(s_panel_led_btn, panel_led_mode_cb, LV_EVENT_CLICKED, NULL);
	}
	if (s_panel_item.type == ITEM_TACH) {
		/* the 10 shift lights above the dial: on / off (the red rim still flashes at the shift point) */
		lv_obj_t* lr = row(right, 300, 44, 6);
		lv_obj_set_flex_flow(lr, LV_FLEX_FLOW_ROW);
		lv_obj_set_flex_align(lr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		s_panel_led = label(lr, &lv_font_montserrat_16, C_TEXT, "");
		lv_obj_set_width(s_panel_led, 180);
		lv_label_set_long_mode(s_panel_led, LV_LABEL_LONG_DOT);
		s_panel_led_btn = pill_button(lr, "Masquer", 110, 42, HEX(0x042C53));
		lv_obj_add_event_cb(s_panel_led_btn, panel_tach_leds_cb, LV_EVENT_CLICKED, NULL);
	}
	if (s_panel_item.type == ITEM_VALUE || s_panel_item.type == ITEM_DIAL) {
		/* a dial draws its alarms as red zones on the rim */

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
	layout_t* l = page_layout(s_gp);
	if (index < 0 || index >= l->count) {
		return;
	}
	s_panel_index = index;
	s_panel_item = l->items[index];
	build_panel(s_panel_item.type == ITEM_BUTTON ? "Bouton"
		: s_panel_item.type == ITEM_VALUE ? "Valeur"
		: s_panel_item.type == ITEM_DIAL ? "Cadran rond (zones rouges = alarmes)"
		: s_panel_item.type == ITEM_TACH ? "Compte-tours rond" : s_panel_item.type == ITEM_STATUS ? "Etat (voyant)" : "Tuile");
}

static void open_bar_panel(int slot) {
	s_panel_index = -1;
	s_panel_slot = slot;
	memset(&s_panel_item, 0, sizeof(s_panel_item));
	s_panel_item.type = ITEM_BUTTON;
	s_panel_item.id = settings()->bar[slot];
	memcpy(s_panel_item.label, settings()->bar_label[slot], LAYOUT_LABEL_LEN);
	char title[48];
	snprintf(title, sizeof(title), T("Bouton %d de la barre du bas"), slot + 1);
	build_panel(title);
}

static void open_item_panel_async(void* p) {
	open_item_panel((int)(uintptr_t)p);
}

/* ------------------------------------------------------------------ drag (edit mode) */

static int32_t s_drag_dx, s_drag_dy;
static bool s_dragged;

static void item_event_cb(lv_event_t* e) {
	const uintptr_t ud = (uintptr_t)lv_event_get_user_data(e);
	const int p = (int)(ud >> 8), i = (int)(ud & 0xFF);
	const lv_event_code_t code = lv_event_get_code(e);
	if (p >= USER_PAGES) {
		return;
	}
	layout_t* l = page_layout(p);
	if (i >= l->count || i >= s_grids[p].count) {
		return;
	}
	const layout_item_t* it = &l->items[i];
	lv_obj_t* o = s_grids[p].views[i].root;

	if (!s_editing || p != s_gp) {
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
			/* snap to the nearest cell; dropped on another tile, the two trade places;
			   refused (no room, outside) = back where it was */
			const float fx = (float)(cell_px_x(it->x) + s_drag_dx - PAD) / (CELL_W + GRID_GAP);
			const float fy = (float)(cell_px_y(it->y) + s_drag_dy - GRID_Y) / (CELL_H + GRID_GAP);
			if (layout_move_or_swap(l, i, (int)lroundf(fx), (int)lroundf(fy))) {
				settings_save(settings());
			}
			lv_async_call(rebuild_async, (void*)(uintptr_t)p);
		} else {
			lv_async_call(open_item_panel_async, (void*)(uintptr_t)i);
		}
		s_dragged = false;
		break;
	case LV_EVENT_PRESS_LOST:
		s_dragged = false;
		lv_async_call(rebuild_async, (void*)(uintptr_t)p);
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
		action_btn_create(&s_bar[i], bar, CELL_W, 54, false); /* one grid column wide */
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
static lv_obj_t* s_edit_name; /* page name button label */

static void show_marks(int p, bool on) {
	for (int k = 0; k < GRID_COLS * GRID_ROWS; k++) {
		if (on) {
			lv_obj_remove_flag(s_grids[p].marks[k], LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_add_flag(s_grids[p].marks[k], LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static void edit_name_refresh(void) {
	lv_label_set_text(s_edit_name, T(settings()->page_name[s_gp]));
}

static void set_edit_visuals(bool on) {
	show_marks(s_gp, on);
	lv_obj_t* content = lv_tabview_get_content(s_tabview);
	if (on) {
		lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE); /* no page swipe while dragging */
		lv_obj_add_flag(s_status_bar, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
		edit_name_refresh();
	} else {
		lv_obj_add_flag(content, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_remove_flag(s_status_bar, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		s_bar[i].ring_cache = 0; /* repaint rings */
	}
}

/* Edits the page on screen; from DIAG, the first page. */
static void enter_edit(void) {
	if (s_editing) {
		return;
	}
	const uint32_t active = lv_tabview_get_tab_active(s_tabview);
	s_gp = active < USER_PAGES ? (int)active : 0;
	s_editing = true;
	lv_tabview_set_active(s_tabview, (uint32_t)s_gp, LV_ANIM_OFF);
	set_edit_visuals(true);
	lv_async_call(rebuild_async, (void*)(uintptr_t)s_gp);
}

static void exit_edit_cb(lv_event_t* e) {
	(void)e;
	s_editing = false;
	settings_save(settings());
	set_edit_visuals(false);
	lv_async_call(rebuild_async, (void*)(uintptr_t)s_gp);
}

/* user data: -1 previous page, +1 next page (wraps, user pages only) */
static void edit_page_cb(lv_event_t* e) {
	const int dir = (int)(intptr_t)lv_event_get_user_data(e);
	const int old = s_gp;
	show_marks(old, false);
	s_gp = (s_gp + dir + USER_PAGES) % USER_PAGES;
	lv_tabview_set_active(s_tabview, (uint32_t)s_gp, LV_ANIM_OFF);
	show_marks(s_gp, true);
	edit_name_refresh();
	rebuild_grid(old);  /* drop its edit outlines */
	rebuild_grid(s_gp); /* add them here */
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
	const int i = layout_add(page_layout(s_gp), it);
	if (i < 0) {
		notice("Plus de place sur la page : supprime ou reduis une tuile.");
		return;
	}
	settings_save(settings());
	rebuild_grid(s_gp);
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

static void add_status_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_STATUS, .w = 1, .h = 1, .id = IND_ALS_ACTIVE, .alarm_lo = NAN, .alarm_hi = NAN };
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

static void add_dial_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = settings_value_item(CH_OIL_PRESS, 0, 0, 1, 2);
	it.type = ITEM_DIAL;
	add_item(it);
}

static void add_tach_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_TACH, .w = 2, .h = 4, .alarm_lo = NAN, .alarm_hi = NAN };
	add_item(it);
}

static void add_tach_noled_cb(lv_event_t* e) {
	(void)e;
	layout_item_t it = { .type = ITEM_TACH, .w = 2, .h = 4, .led = TACH_NO_LEDS, .alarm_lo = NAN, .alarm_hi = NAN };
	add_item(it);
}

/* "+ Jauge": the rev counters, the gear tile and the round dial share one button. */
static void gauge_pick_cb(lv_event_t* e) {
	lv_event_cb_t cb = (lv_event_cb_t)lv_event_get_user_data(e);
	modal_close();
	cb(e);
}

static void add_gauge_cb(lv_event_t* e) {
	(void)e;
	lv_obj_t* panel = modal_open(520, 344);
	lv_obj_t* t = label(panel, &lv_font_montserrat_28, C_TEXT, "Ajouter une jauge");
	lv_obj_align(t, LV_ALIGN_TOP_LEFT, 6, 0);
	lv_obj_t* col = row(panel, 490, 264, 10);
	lv_obj_align(col, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_ROW_WRAP);
	static const struct { const char* text; lv_event_cb_t cb; } k[] = {
		{ "Compte-tours rond", add_tach_cb }, { "C.-tours sans LED", add_tach_noled_cb },
		{ "Cadran rond", add_dial_cb }, { "Barre RPM", add_rpm_cb }, { "Rapport + vitesse", add_gear_cb },
	};
	for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
		lv_obj_add_event_cb(pill_button(col, k[i].text, 235, 56, HEX(0x042C53)), gauge_pick_cb, LV_EVENT_CLICKED, (void*)k[i].cb);
	}
	lv_obj_add_event_cb(pill_button(col, "Annuler", 480, 56, C_PILL), modal_cancel_cb, LV_EVENT_CLICKED, NULL);
}

/* ---- page panel: rename, defaults */

static void page_name_done(const char* text) {
	dash_settings_t* st = settings();
	if (text && text[0]) {
		snprintf(st->page_name[s_gp], PAGE_NAME_LEN, "%s", text);
	} else {
		/* "Defaut" / empty: back to the original name */
		snprintf(st->page_name[s_gp], PAGE_NAME_LEN, "%s", settings_default_page_name(s_gp));
	}
	settings_save(st);
	tab_set_name(s_gp);
	edit_name_refresh();
	modal_close();
}

static void page_rename_cb(lv_event_t* e) {
	(void)e;
	kb_open("Nom de l'onglet (9 caracteres max, vide = nom d'origine)", settings()->page_name[s_gp],
		PAGE_NAME_LEN - 1, "Defaut", page_name_done);
}

static void page_reset_cb(lv_event_t* e) {
	(void)e;
	dash_settings_t* st = settings();
	char name[PAGE_NAME_LEN];
	memcpy(name, st->page_name[s_gp], sizeof(name)); /* keep the user's name, reset the tiles */
	settings_default_page(st, s_gp);
	memcpy(st->page_name[s_gp], name, sizeof(name));
	settings_save(st);
	modal_close();
	rebuild_grid(s_gp);
}

static void page_gauges_cb(lv_event_t* e) {
	(void)e;
	settings_preset_gauges(settings(), s_gp); /* tab name kept */
	settings_save(settings());
	modal_close();
	rebuild_grid(s_gp);
}

static void page_clear_cb(lv_event_t* e) {
	(void)e;
	page_layout(s_gp)->count = 0;
	settings_save(settings());
	modal_close();
	rebuild_grid(s_gp);
}

static void bar_reset_cb(lv_event_t* e) {
	(void)e;
	dash_settings_t* st = settings();
	settings_default_bar(st);
	memset(st->bar_label, 0, sizeof(st->bar_label));
	settings_save(st);
	for (int i = 0; i < BAR_SLOTS; i++) {
		action_btn_bind(&s_bar[i], st->bar[i], st->bar_label[i]);
	}
	modal_close();
}

static void page_panel_cb(lv_event_t* e) {
	(void)e;
	lv_obj_t* panel = modal_open(520, 400);
	char title[48];
	snprintf(title, sizeof(title), T("Page %d : %s"), s_gp + 1, T(settings()->page_name[s_gp]));
	lv_obj_t* t = label(panel, &lv_font_montserrat_28, C_TEXT, title);
	lv_obj_align(t, LV_ALIGN_TOP_LEFT, 6, 0);
	lv_obj_t* col = row(panel, 490, 300, 10);
	lv_obj_align(col, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_flex_flow(col, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_add_event_cb(pill_button(col, "Renommer l'onglet", 480, 56, HEX(0x042C53)), page_rename_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(col, "Page d'origine", 235, 56, C_PILL), page_reset_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(col, "Page vide", 235, 56, HEX(0x501313)), page_clear_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(col, "Modele cadrans", 235, 56, HEX(0x042C53)), page_gauges_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(col, "Barre d'origine", 235, 56, C_PILL), bar_reset_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(pill_button(col, "Fermer", 480, 56, HEX(0x0F6E56)), modal_cancel_cb, LV_EVENT_CLICKED, NULL);
}

static lv_obj_t* edit_button(const char* text, int w, lv_color_t bg, lv_event_cb_t cb, void* ud) {
	lv_obj_t* b = pill_button(s_edit_bar, text, w, 44, bg);
	lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_16, 0);
	lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
	return b;
}

static void create_edit_bar(lv_obj_t* scr) {
	s_edit_bar = row(scr, BOARD_LCD_H_RES - 2 * PAD, STATUS_H, 4);
	lv_obj_align(s_edit_bar, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_set_flex_flow(s_edit_bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(s_edit_bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	/* page: < name > (tap the name: rename / defaults) */
	edit_button("<", 44, C_PILL, edit_page_cb, (void*)(intptr_t)-1);
	lv_obj_t* name = edit_button("", 124, HEX(0x185FA5), page_panel_cb, NULL);
	s_edit_name = lv_obj_get_child(name, 0);
	lv_obj_set_width(s_edit_name, 116);
	lv_obj_set_style_text_align(s_edit_name, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(s_edit_name, LV_LABEL_LONG_DOT);
	lv_obj_center(s_edit_name);
	edit_button(">", 44, C_PILL, edit_page_cb, (void*)(intptr_t)1);
	edit_button("+ Valeur", 92, HEX(0x042C53), add_value_cb, NULL);
	edit_button("+ Bouton", 92, HEX(0x042C53), add_button_cb, NULL);
	edit_button("+ Etat", 76, HEX(0x042C53), add_status_cb, NULL);
	edit_button("+ Jauge", 166, C_PILL, add_gauge_cb, NULL);
	edit_button("Fini", 82, HEX(0x0F6E56), exit_edit_cb, NULL);
	lv_obj_add_flag(s_edit_bar, LV_OBJ_FLAG_HIDDEN);
}
