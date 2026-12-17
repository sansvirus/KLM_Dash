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
#include "boot_logo.h"
#include "channels.h"
#include "dash_state.h"
#include "lang.h"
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
/* dark style (STYLE_DARK): the epicEFI dash look, grey tiles without category colours */
#define C_DARK_TILE HEX(0x2B2B2B)
#define C_DARK_TITLE HEX(0xBEBEBE)
/* race style (STYLE_RACE) */
#define C_RACE_BOX HEX(0x2C2C2C)   /* value box, unfilled part */
#define C_RACE_FILL HEX(0xE39A2B)  /* value box fill, lit rev segments */
#define C_RACE_UNLIT HEX(0xCDCDCD) /* rev segments above the rpm */
#define C_RACE_LINE HEX(0x9A9A9A)  /* brackets, base line */
#define C_RACE_TEXT HEX(0xF2F2F2)
#define C_RACE_DIM HEX(0xC8C8C8)
#define C_RACE_RED HEX(0xE0281E)
/*
 * Analog themes (STYLE_CLASSIC and after): the same dials and tiles, painted with one palette.
 * Colours are 0xRRGGBB. A new theme is one more line here, one STYLE_* and its name in settings_style_name().
 */
typedef struct {
	uint32_t face;      /* dial face inside the bezel */
	bool chrome;        /* silver bezel lit from above, else a plain ring of `bezel` */
	uint32_t bezel;
	uint32_t band;      /* 0 = none, else a coloured ring under the ticks and numbers, along the scale */
	uint32_t ink;       /* ticks and numbers */
	bool glow;          /* a soft halo under ticks and numbers (back-lit look) */
	uint32_t inner;     /* texts on the face: epicEFI, readouts */
	uint32_t dim;       /* small texts: units, 1/min */
	uint32_t red;       /* red zone */
	uint32_t needle;
	uint32_t hub, hub_ring;
	uint32_t tile, frame, title; /* value tiles: background, 2 px frame, title */
	/* optional, 0 / false in the older themes */
	uint32_t tick;      /* with a band: ticks on the dark ring outside the band in this colour (red in the red zone),
	                       the band then holds only the numbers, full size */
	bool carbon;        /* a carbon weave in the centre, inside the band */
} theme_t;

static const theme_t THEMES[] = {
	/* STYLE_CLASSIC */ { 0x000000, true, 0x8E8E8E, 0, 0xF4F4F4, false, 0xF4F4F4, 0xBEBEBE, 0xD42A20, 0xF2602A,
	                      0x111111, 0x8E8E8E, 0x101010, 0x8C8C8C, 0xBEBEBE },
	/* STYLE_NIGHT */   { 0x000000, false, 0x3A1606, 0, 0xFF5A1E, true, 0xFF6A2A, 0xD8461A, 0xFF1E0A, 0xFF6A2A,
	                      0x0A0402, 0x5A2410, 0x080302, 0x4A1C0A, 0xD8461A },
	/* STYLE_BLUE */    { 0x0A2440, false, 0x6FB6E8, 0, 0xFFFFFF, false, 0xFFFFFF, 0x9CC8EC, 0xE0242A, 0xE53935,
	                      0x081A2E, 0x6FB6E8, 0x0A1B2E, 0x2E6EA0, 0x9CC8EC },
	/* STYLE_YELLOW */  { 0x0A0A0A, false, 0x1A1A1A, 0xF2C200, 0x111111, false, 0xFFFFFF, 0xF2C200, 0xE4202A, 0xD7261E,
	                      0x0A0A0A, 0xF2C200, 0x141414, 0xF2C200, 0xF2C200 },
	/* STYLE_CUP */     { 0x050505, true, 0x8E8E8E, 0xCFC9BC, 0x161616, false, 0xFF3B1F, 0xA9A49A, 0xD8201A, 0xF4F4F4,
	                      0x101010, 0xA0A0A0, 0x080808, 0x3A3A3A, 0xFF3B1F, 0xEDEDED, true },
};
_Static_assert(sizeof(THEMES) / sizeof(THEMES[0]) == STYLE_CLASSIC_LAST - STYLE_CLASSIC + 1, "one theme per analog style");

/* Share Tech (SIL OFL 1.1, fonts/OFL-ShareTech.txt): 56 and 80 hold digits and - + . , : N R only */
LV_FONT_DECLARE(font_sharetech_16);
LV_FONT_DECLARE(font_sharetech_22);
LV_FONT_DECLARE(font_sharetech_30);
LV_FONT_DECLARE(font_sharetech_40);
LV_FONT_DECLARE(font_sharetech_56);
LV_FONT_DECLARE(font_sharetech_80);
/* Racing Sans One (SIL OFL 1.1, fonts/OFL-RacingSansOne.txt): only the letters of "epicEFI" */
LV_FONT_DECLARE(font_racing_28);
LV_FONT_DECLARE(font_racing_40);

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
	lv_label_set_text(l, T(text)); /* fixed texts are written in French, shown in the screen language */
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

/* ------------------------------------------------------------------ relief (gloss) */

/*
 * Relief: a white sheen fading from the top edge to nothing at mid-height, plus a 1 px
 * highlight on the top rim. One extra object per tile, drawn behind the text; no shadows
 * (invisible on the black background, and the most expensive thing LVGL can draw).
 */
#define GLOSS_TILE 26   /* sheen opacity at the top edge (0-255) */
#define GLOSS_BUTTON 34

static bool relief_on(void) {
	return settings()->flat_style == STYLE_RELIEF;
}

/* an analog theme: classic dials and framed tiles, palette from theme() */
static bool classic_on(void) {
	return settings()->flat_style >= STYLE_CLASSIC && settings()->flat_style <= STYLE_CLASSIC_LAST;
}

/* race display (STYLE_RACE): segment rev bar, value boxes with their scale; dials as the dark style */
static bool race_on(void) {
	return settings()->flat_style == STYLE_RACE;
}

static const theme_t* theme(void) {
	return &THEMES[classic_on() ? settings()->flat_style - STYLE_CLASSIC : 0];
}

/* dark tile layout: the dark style and the classic one (which only adds silver frames and analog dials) */
static bool dark_on(void) {
	return settings()->flat_style == STYLE_DARK || classic_on() || race_on();
}

static const char* style_name(void) {
	return T(settings_style_name(settings()->flat_style));
}

/*
 * The sheen is a generated A8 image (alpha only, drawn white), not an LVGL gradient: on the RGB565
 * panels a faint white gradient over a dark tile has only 3 to 6 output levels, which showed as
 * stripes (photo 2026-12-04). Here the falloff is eased, a 4x4 ordered dither spreads each step over
 * neighbouring pixels, and the top corners are rounded in the image itself (no clip mask, LVGL's fast
 * A8 path). One image per size, generated once and kept.
 */
#define SHEEN_CACHE 32
#define SHEEN_DITHER 12.0f /* alpha units, about one RGB565 red step over a dark tile */

typedef struct {
	uint16_t w, h;
	uint8_t r, opa;
	lv_image_dsc_t dsc;
} sheen_t;

static sheen_t s_sheen[SHEEN_CACHE];
static int s_sheen_count;

static const uint8_t BAYER4[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

/* Coverage (0..1) of pixel (x, y) by the rounded top corners of a w-wide box with radius r. */
static float corner_cover(int x, int y, int w, int r) {
	if (r <= 0 || y >= r) {
		return 1.0f;
	}
	const float py = (float)y + 0.5f, px = (float)x + 0.5f;
	float cx;
	if (px < (float)r) {
		cx = (float)r;
	} else if (px > (float)(w - r)) {
		cx = (float)(w - r);
	} else {
		return 1.0f;
	}
	const float d = sqrtf((px - cx) * (px - cx) + (py - (float)r) * (py - (float)r));
	const float c = (float)r - d + 0.5f;
	return c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
}

static const lv_image_dsc_t* sheen_get(int w, int h, int r, int opa) {
	for (int i = 0; i < s_sheen_count; i++) {
		const sheen_t* c = &s_sheen[i];
		if (c->w == w && c->h == h && c->r == r && c->opa == opa) {
			return &c->dsc;
		}
	}
	if (s_sheen_count >= SHEEN_CACHE || w <= 0 || h <= 1) {
		return NULL;
	}
	uint8_t* px = malloc((size_t)w * (size_t)h);
	if (!px) {
		return NULL;
	}
	const float rim = opa * 2.0f > 255.0f ? 255.0f : opa * 2.0f;
	for (int y = 0; y < h; y++) {
		const float t = 1.0f - (float)y / (float)(h - 1);
		const float a = (float)opa * t * t; /* eased: bright at the rim, long soft tail */
		const float amp = SHEEN_DITHER * (a < SHEEN_DITHER ? a / SHEEN_DITHER : 1.0f);
		for (int x = 0; x < w; x++) {
			float v = y == 0 ? rim : a + ((BAYER4[y & 3][x & 3] + 0.5f) / 16.0f - 0.5f) * amp;
			v *= corner_cover(x, y, w, r);
			px[y * w + x] = (uint8_t)(v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v + 0.5f));
		}
	}
	sheen_t* c = &s_sheen[s_sheen_count++];
	c->w = (uint16_t)w;
	c->h = (uint16_t)h;
	c->r = (uint8_t)r;
	c->opa = (uint8_t)opa;
	memset(&c->dsc, 0, sizeof(c->dsc));
	c->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	c->dsc.header.cf = LV_COLOR_FORMAT_A8;
	c->dsc.header.w = (uint32_t)w;
	c->dsc.header.h = (uint32_t)h;
	c->dsc.header.stride = (uint32_t)w;
	c->dsc.data_size = (uint32_t)(w * h);
	c->dsc.data = px;
	return &c->dsc;
}

/* `w` x `h`: the parent's outer size. Returns the sheen, already shown or hidden per the setting. */
static lv_obj_t* gloss_add(lv_obj_t* parent, int w, int h, int radius, lv_opa_t opa) {
	const int32_t bw = lv_obj_get_style_border_width(parent, 0);
	const int gw = w - 2 * (int)bw, gh = (h - 2 * (int)bw) * 11 / 20;
	const int gr = radius > bw ? radius - (int)bw : 0;
	const lv_image_dsc_t* img = sheen_get(gw, gh, gr > gh ? gh : gr, opa);
	if (!img) {
		return NULL; /* out of memory or cache: plain tile, nothing breaks */
	}
	lv_obj_t* g = lv_image_create(parent);
	lv_image_set_src(g, img);
	/* child (0, 0) sits inside border + padding: step back over the padding to the border */
	lv_obj_set_pos(g, -lv_obj_get_style_pad_left(parent, 0), -lv_obj_get_style_pad_top(parent, 0));
	lv_obj_set_style_image_recolor(g, HEX(0xFFFFFF), 0); /* an A8 image is drawn in its recolor */
	lv_obj_set_style_image_recolor_opa(g, LV_OPA_COVER, 0);
	lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(g, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_move_to_index(g, 0); /* behind the labels */
	if (!relief_on()) {
		lv_obj_add_flag(g, LV_OBJ_FLAG_HIDDEN);
	}
	return g;
}

static void gloss_show(lv_obj_t* g, bool on) {
	if (!g) return;
	if (on) lv_obj_remove_flag(g, LV_OBJ_FLAG_HIDDEN);
	else lv_obj_add_flag(g, LV_OBJ_FLAG_HIDDEN);
}

/* ------------------------------------------------------------------ tiles */

typedef struct {
	lv_obj_t* box;
	lv_obj_t* title;
	lv_obj_t* value;
	lv_obj_t* unit;
	lv_obj_t* bar;
	lv_obj_t *lo, *hi; /* race layout only: the scale ends above the box */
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
	gloss_add(t.box, w, h, TILE_RADIUS, GLOSS_TILE);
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

	if (t->lo) { /* race layout: the box fills with the value, all red in alarm (flashing) */
		const bool al = tile_alarm(t, vb);
		set_bg(t->bar, &t->bg_cache, al && !FLASH_SLOW ? C_RACE_RED : C_RACE_BOX, LV_PART_MAIN);
		set_bg(t->bar, &t->border_cache, al ? C_RACE_RED : C_RACE_FILL, LV_PART_INDICATOR);
		set_fg(t->title, &t->title_cache, al ? C_ALARM_FG : C_RACE_DIM);
		set_fg(t->value, &t->value_cache, isnan(v) || !s_snap.ecu_link_ok ? C_SUBTLE : C_RACE_TEXT);
		return;
	}
	const bool alarm = tile_alarm(t, vb);
	/* An alarm tile flashes: solid red, then outlined, at 2.5 Hz. */
	const bool flash = alarm && FLASH_SLOW;
	const bool dark = dark_on();
	const bool classic = classic_on();
	const theme_t* th = theme();
	set_bg(t->box, &t->bg_cache, alarm && !flash ? C_ALARM_BG : (classic ? HEX(th->tile) : dark ? C_DARK_TILE : C_TILE), 0);
	set_border(t->box, &t->border_cache, alarm ? C_ALARM_BORDER : (classic ? HEX(th->frame) : dark ? C_DARK_TILE : HEX(CAT[c->cat].border)));
	if (dark && !classic && (lv_obj_get_style_border_width(t->box, 0) != 0) != alarm) {
		lv_obj_set_style_border_width(t->box, alarm ? 2 : 0, 0); /* dark style: a border only in alarm */
	}
	set_fg(t->title, &t->title_cache, alarm ? C_ALARM_FG : (classic ? HEX(th->title) : dark ? C_DARK_TITLE : HEX(CAT[c->cat].title)));
	set_fg(t->value, &t->value_cache, isnan(v) || !s_snap.ecu_link_ok ? C_SUBTLE : (classic && !alarm ? HEX(th->inner) : C_TEXT));
}

/*
 * Dark style: title and unit centred on top ("Eau °C"), value centred below, no level bar.
 * Call after tile_bind() and after a custom title is set.
 */
static void tile_dark_layout(tile_t* t, bool big) {
	const char* unit = lv_label_get_text(t->unit);
	char title[40];
	if (unit[0]) {
		snprintf(title, sizeof(title), "%s %s", lv_label_get_text(t->title), strcmp(unit, "C") == 0 ? "\xC2\xB0" "C" : unit);
		lv_label_set_text(t->title, title);
	}
	lv_obj_add_flag(t->unit, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(t->bar, LV_OBJ_FLAG_HIDDEN);
	/* dark: no border (it had the tile's colour), one rounded shape less per redraw; classic: a silver frame */
	lv_obj_set_style_border_width(t->box, classic_on() ? 2 : 0, 0);
	lv_obj_set_style_text_font(t->title, big ? &font_sharetech_22 : &font_sharetech_16, 0);
	lv_obj_set_size(t->title, lv_pct(100), lv_font_get_line_height(big ? &font_sharetech_22 : &font_sharetech_16));
	lv_obj_set_style_text_align(t->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_label_set_long_mode(t->title, LV_LABEL_LONG_DOT);
	lv_obj_align(t->title, LV_ALIGN_TOP_MID, 0, 0);
	lv_obj_align(t->value, LV_ALIGN_CENTER, 0, big ? 12 : 9);
	lv_obj_set_style_pad_left(t->box, 8, 0);
}

/* A bracket: thin lines on the left, right and bottom ("|___|"), as on race displays. */
static lv_obj_t* race_bracket(lv_obj_t* parent, int x, int y, int w, int h) {
	lv_obj_t* b = box(parent, C_BG, 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(b, 2, 0);
	lv_obj_set_style_border_color(b, C_RACE_LINE, 0);
	lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_RIGHT | LV_BORDER_SIDE_BOTTOM, 0);
	lv_obj_set_size(b, w, h);
	lv_obj_set_pos(b, x, y);
	lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
	return b;
}

/*
 * Race style: the scale on top (min, unit, max) over a bracket, the value in a grey box that fills
 * from the left with the value (the level bar, full height), the name in a bracket below.
 * `w` x `h` is the tile's outer size. Call after tile_bind() and after a custom title is set.
 */
static void tile_race_layout(tile_t* t, int w, int h) {
	const channel_t* c = channel_get(t->channel);
	const bool big = h >= 120;
	const lv_font_t* sf = big ? &font_sharetech_22 : &font_sharetech_16;
	const int lh = lv_font_get_line_height(sf), pad = 2, cw = w - 2 * pad, ch = h - 2 * pad;
	lv_obj_set_style_bg_color(t->box, C_BG, 0);
	lv_obj_set_style_border_width(t->box, 0, 0);
	lv_obj_set_style_radius(t->box, 0, 0);
	lv_obj_set_style_pad_all(t->box, pad, 0);
	char buf[16];
	t->lo = label(t->box, sf, C_RACE_DIM, "");
	fmt_value(buf, sizeof(buf), c->fmt, c->min);
	lv_label_set_text(t->lo, buf);
	lv_obj_align(t->lo, LV_ALIGN_TOP_LEFT, 6, -2);
	t->hi = label(t->box, sf, C_RACE_DIM, "");
	fmt_value(buf, sizeof(buf), c->fmt, c->max);
	lv_label_set_text(t->hi, buf);
	lv_obj_align(t->hi, LV_ALIGN_TOP_RIGHT, -6, -2);
	if (strcmp(lv_label_get_text(t->unit), "C") == 0) lv_label_set_text(t->unit, "\xC2\xB0" "C");
	lv_obj_set_style_text_font(t->unit, sf, 0);
	lv_obj_set_style_text_color(t->unit, C_RACE_DIM, 0);
	lv_obj_align(t->unit, LV_ALIGN_TOP_MID, 0, 2);
	race_bracket(t->box, 0, lh - 2, cw, 6);
	const int by = lh + 7, bh = ch - by - lh - 2;
	lv_obj_remove_flag(t->bar, LV_OBJ_FLAG_HIDDEN);
	lv_obj_set_size(t->bar, cw - 12, bh);
	lv_obj_align(t->bar, LV_ALIGN_TOP_MID, 0, by);
	lv_obj_set_style_radius(t->bar, 0, LV_PART_MAIN);
	lv_obj_set_style_radius(t->bar, 0, LV_PART_INDICATOR);
	lv_obj_set_style_bg_opa(t->bar, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(t->bar, LV_OPA_COVER, LV_PART_INDICATOR);
	const lv_font_t* vf = bh >= 64 ? &font_sharetech_56 : bh >= 44 ? &font_sharetech_40 : &font_sharetech_30;
	lv_obj_set_style_text_font(t->value, vf, 0);
	lv_obj_align(t->value, LV_ALIGN_TOP_MID, 0, by + (bh - lv_font_get_line_height(vf)) / 2 + 1);
	lv_obj_move_foreground(t->value);
	race_bracket(t->box, 0, ch - lh / 2 - 9, cw, 9);
	lv_obj_set_style_text_font(t->title, sf, 0);
	lv_obj_set_style_bg_color(t->title, C_BG, 0);
	lv_obj_set_style_bg_opa(t->title, LV_OPA_COVER, 0);
	lv_obj_set_style_pad_hor(t->title, 5, 0);
	lv_point_t ts;
	lv_text_get_size(&ts, lv_label_get_text(t->title), sf, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_label_set_long_mode(t->title, LV_LABEL_LONG_DOT);
	lv_obj_set_size(t->title, (ts.x + 10 < cw - 24 ? ts.x + 10 : cw - 24), lh); /* width: text + padding */
	lv_obj_set_style_text_align(t->title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(t->title, LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_move_foreground(t->title);
}

/* ------------------------------------------------------------------ status bar + pages */

static lv_obj_t* s_tabview;
/* pages 0..USER_PAGES-1 are user grids (settings.h, names renamable), DIAG is fixed */
enum { PAGE_DIAG = USER_PAGES, PAGE_COUNT };

static const char* page_name(int i) {
	/* a default name ("COURSE") follows the language; a name the user typed is shown as typed */
	return i < USER_PAGES ? T(settings()->page_name[i]) : "DIAG";
}

/*
 * Top bar: page tabs on the left, as one segmented strip of large targets (about 88 x 46 px,
 * reacting on press so a finger sliding in a moving car still switches); ECU state and the two
 * alerts that matter while driving on the right. LAUNCH / ALS state lives on their own buttons
 * in the bottom bar (ring colour), so it is not repeated here.
 */
#define TAB_W (BOARD_LCD_H_RES >= 1024 ? 104 : 88) /* wider tabs on the 1024 px P4 screen */
#define TAB_H 46
#define TAB_ACTIVE_BG HEX(0x185FA5)

typedef struct {
	lv_obj_t* obj;
	lv_obj_t* text;
	lv_obj_t* gloss;
	uint32_t bg_cache, fg_cache;
} tab_t;
static tab_t s_tabs[PAGE_COUNT];
static pill_t st_ecu, st_cel, st_cut;

static void update_status_bar(void);

/* Tab text from the page name; 8-9 characters drop to the 14 px font to fit 88 px. */
static void tab_set_name(int i) {
	const char* n = page_name(i);
	lv_obj_set_style_text_font(s_tabs[i].text, strlen(n) > 7 ? &lv_font_montserrat_14 : &lv_font_montserrat_16, 0);
	lv_label_set_text(s_tabs[i].text, n);
}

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
		t->text = label(t->obj, &lv_font_montserrat_16, C_DIM, "");
		lv_obj_set_width(t->text, TAB_W - 6);
		lv_obj_set_style_text_align(t->text, LV_TEXT_ALIGN_CENTER, 0);
		lv_label_set_long_mode(t->text, LV_LABEL_LONG_DOT);
		lv_obj_center(t->text);
		tab_set_name(i);
		t->gloss = gloss_add(t->obj, TAB_W, TAB_H, TAB_H / 2, GLOSS_BUTTON);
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
	} else if (!e->dash_link_ok && settings()->ecu_proto != ECU_PROTO_SPEEDUINO) {
		/* Speeduino never acknowledges the dash (read-only): heard = OK */
		set_text(st_ecu.text, T("LIEN"));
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

/* ------------------------------------------------------------------ grid pages */

#include "ui_course_part.inc"

/* ------------------------------------------------------------------ DIAG page */

static lv_obj_t* diag_label;
static lv_obj_t* demo_switch;
static lv_obj_t* s_style_btn; /* DIAG Relief / Plat, relabelled when KLM Studio changes the style */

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
	lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), s_fps_shown ? "FPS off" : "FPS on");
}

static lv_obj_t* s_unit_btn[3];
static const float STOICH_PRESETS[4] = { 14.7f, 14.1f, 9.8f, 6.4f }; /* essence, E10, E85, methanol */

static void unit_labels_refresh(void) {
	char buf[32];
	const dash_settings_t* st = settings();
	snprintf(buf, sizeof(buf), T("Pression %s"), channels_pressure_unit_name(st->pressure_unit));
	lv_label_set_text(lv_obj_get_child(s_unit_btn[0], 0), buf);
	lv_label_set_text(lv_obj_get_child(s_unit_btn[1], 0), T(st->mixture_unit == MIXTURE_AFR ? "Melange AFR" : "Melange lambda"));
	snprintf(buf, sizeof(buf), T("Stoech %.1f"), (double)st->stoich);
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
	/* titles, units and formats changed: rebuild every page */
	rebuild_all_grids();
}

/* Relief -> flat -> dark: rebuilds the pages, toggles the persistent objects (tabs, bottom bar). */
static void style_cb(lv_event_t* e) {
	dash_settings_t* st = settings();
	st->flat_style = (uint8_t)((st->flat_style + 1) % (STYLE_LAST + 1)); /* Relief, Plat, Sombre, then the analog themes */
	settings_save(st);
	lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), style_name());
	for (int i = 0; i < PAGE_COUNT; i++) {
		gloss_show(s_tabs[i].gloss, relief_on());
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		gloss_show(s_bar[i].gloss, relief_on());
	}
	rebuild_all_grids();
}

static const char* ecu_name(void) {
	return settings()->ecu_proto == ECU_PROTO_SPEEDUINO ? "Speeduino (CAN)" : "epicEFI (KLM)";
}

/* epicEFI <-> Speeduino: the decoder changes at once, the received values start again from "--". */
static void ecu_cb(lv_event_t* e) {
	dash_settings_t* st = settings();
	st->ecu_proto = st->ecu_proto == ECU_PROTO_SPEEDUINO ? ECU_PROTO_KLM : ECU_PROTO_SPEEDUINO;
	settings_save(st);
	dash_state_set_protocol(st->ecu_proto);
	lv_label_set_text(lv_obj_get_child(lv_event_get_target(e), 0), ecu_name());
}

/* Francais <-> English: saved, then the whole UI is rebuilt in the new language (relang_async). */
static void relang_async(void* ud);

static void lang_cb(lv_event_t* e) {
	(void)e;
	dash_settings_t* st = settings();
	st->lang = st->lang == LANG_EN ? LANG_FR : LANG_EN;
	settings_save(st);
	settings_apply_units(st); /* language first, then the channel names */
	lv_async_call(relang_async, NULL);
}

static void edit_pages_cb(lv_event_t* e) {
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

	/* which ECU feeds the dash */
	lv_obj_t* er = row(card, 470, 50, 10);
	lv_obj_align(er, LV_ALIGN_BOTTOM_LEFT, 0, -84);
	lv_obj_set_flex_flow(er, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(er, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	label(er, &lv_font_montserrat_16, C_DIM, "ECU");
	lv_obj_t* ecu = pill_button(er, ecu_name(), 230, 48, HEX(0x042C53));
	lv_obj_set_style_text_font(lv_obj_get_child(ecu, 0), &lv_font_montserrat_16, 0);
	lv_obj_add_event_cb(ecu, ecu_cb, LV_EVENT_CLICKED, NULL);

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

	label(side, &lv_font_montserrat_14, C_DIM, "Ou appui long sur une page\n(tuile ou fond vide)");
	lv_obj_t* edit = pill_button(side, "Modifier les pages", 230, 52, HEX(0x042C53));
	lv_obj_add_event_cb(edit, edit_pages_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t* opts = row(side, 248, 52, 6);
	lv_obj_set_flex_flow(opts, LV_FLEX_FLOW_ROW);
	lv_obj_t* fps = pill_button(opts, "FPS on", 78, 52, C_PILL);
	lv_obj_add_event_cb(fps, fps_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t* style = pill_button(opts, style_name(), 92, 52, C_PILL);
	lv_obj_add_event_cb(style, style_cb, LV_EVENT_CLICKED, NULL);
	s_style_btn = style;
	/* language: shows the current one, a tap switches */
	lv_obj_t* lang = pill_button(opts, lang_get() == LANG_EN ? "EN" : "FR", 66, 52, HEX(0x042C53));
	lv_obj_add_event_cb(lang, lang_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t* small[3] = { fps, style, lang };
	for (int i = 0; i < 3; i++) {
		lv_obj_set_style_text_font(lv_obj_get_child(small[i], 0), &lv_font_montserrat_16, 0);
	}
}

bool ui_replace_settings(const dash_settings_t* s) {
	if (s_editing) {
		return false; /* someone is editing on the screen: do not pull the pages from under them */
	}
	dash_settings_t* st = settings();
	*st = *s;
	settings_apply_units(st);
	dash_state_set_demo(st->demo);
	if (st->demo) {
		lv_obj_add_state(demo_switch, LV_STATE_CHECKED);
	} else {
		lv_obj_remove_state(demo_switch, LV_STATE_CHECKED);
	}
	unit_labels_refresh();
	lv_label_set_text(lv_obj_get_child(s_style_btn, 0), style_name());
	for (int i = 0; i < PAGE_COUNT; i++) {
		gloss_show(s_tabs[i].gloss, relief_on());
	}
	for (int i = 0; i < BAR_SLOTS; i++) {
		gloss_show(s_bar[i].gloss, relief_on());
	}
	for (int p = 0; p < USER_PAGES; p++) {
		tab_set_name(p);
	}
	rebuild_all_grids();
	update_button_bar();
	return true;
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
	if (settings()->ecu_proto == ECU_PROTO_SPEEDUINO) {
		/* read-only: Speeduino's "Haltech" CAN broadcast, no identity, no codes, nothing sent */
		snprintf(text, sizeof(text),
			T("Carte : %s\n"
			"ECU : Speeduino, broadcast CAN Haltech\n"
			"Lecture seule : les boutons n'envoient rien\n"
			"Liaison : %s\n"
			"Trames recues %lu  %s"),
			BOARD_NAME, s_snap.ecu_link_ok ? "OK" : T("aucune trame 0x360"),
			(unsigned long)e->rx_good, s_snap.bus_off ? "BUS-OFF" : "");
		set_text(diag_label, text);
		return;
	}
	snprintf(text, sizeof(text),
		T("Carte : %s\n"
		"Protocole ECU %u.%u  %s\n"
		"Firmware ECU %lu   uptime %u s\n"
		"Codes defaut (%u) : %s\n"
		"Coupure essence %u   allumage %u\n"
		"RX %lu   CRC %lu   compteur %lu\n"
		"TX %lu   erreurs %lu  %s\n"
		"Ventilos %s/%s  pompe %s  DFCO %s"),
		BOARD_NAME,
		e->proto_major, e->proto_minor, e->seen[KLM_IDENT] ? (proto_ok ? "OK" : "INCOMPATIBLE") : T("(attente)"),
		(unsigned long)e->fw_version, e->uptime_s,
		e->dtc_count, n ? dtc : T("aucun"),
		e->fuel_cut_code, e->spark_cut_code,
		(unsigned long)e->rx_good, (unsigned long)e->rx_crc_errors, (unsigned long)e->rx_counter_errors,
		(unsigned long)s_snap.tx_count, (unsigned long)s_snap.tx_errors, s_snap.bus_off ? "BUS-OFF" : "",
		on_off(e->fan1), on_off(e->fan2), on_off(e->fuel_pump), on_off(e->dfco));
	set_text(diag_label, text);
}

/* ------------------------------------------------------------------ boot logo */

/*
 * KL Motorsport logo over everything at power-on: fades in, a stripe in the logo's yellow-to-red
 * sweeps under it, then it fades out as soon as the ECU answers (at least SPLASH_MIN_MS so the logo
 * is seen), or at SPLASH_MAX_MS without an ECU. Never holds the dash longer than that.
 */
#define SPLASH_MIN_MS 1200
#define SPLASH_MAX_MS 2000
#define SPLASH_FADE_MS 300

static lv_obj_t* s_splash;
static uint32_t s_splash_t0;

static void splash_width_cb(void* obj, int32_t v) {
	lv_obj_set_width((lv_obj_t*)obj, v);
}

static void splash_create(void) {
	s_splash = box(lv_layer_top(), C_BG, 0);
	lv_obj_set_size(s_splash, BOARD_LCD_H_RES, BOARD_LCD_V_RES);
	lv_obj_add_flag(s_splash, LV_OBJ_FLAG_CLICKABLE); /* no touch reaches the pages meanwhile */

	lv_obj_t* logo = lv_image_create(s_splash);
	lv_image_set_src(logo, &boot_logo);
	lv_obj_align(logo, LV_ALIGN_CENTER, 0, -12);
	lv_obj_fade_in(logo, 400, 0);

	lv_obj_t* stripe = box(s_splash, HEX(0xFFD200), 2);
	lv_obj_set_size(stripe, 0, 4);
	lv_obj_align_to(stripe, logo, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 18);
	lv_obj_set_style_bg_grad_color(stripe, HEX(0xFF3B30), 0);
	lv_obj_set_style_bg_grad_dir(stripe, LV_GRAD_DIR_HOR, 0);
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, stripe);
	lv_anim_set_exec_cb(&a, splash_width_cb);
	lv_anim_set_values(&a, 0, (int32_t)boot_logo.header.w);
	lv_anim_set_duration(&a, SPLASH_MIN_MS - 200);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_start(&a);

	s_splash_t0 = dash_now_ms();
}

/* From the refresh timer: closes the logo when its time is up. */
static void splash_tick(void) {
	if (!s_splash) {
		return;
	}
	const uint32_t shown = s_now_ms - s_splash_t0;
	if ((shown >= SPLASH_MIN_MS && s_snap.ecu_link_ok) || shown >= SPLASH_MAX_MS) {
		lv_obj_fade_out(s_splash, SPLASH_FADE_MS, 0);
		lv_obj_delete_delayed(s_splash, SPLASH_FADE_MS + 50);
		s_splash = NULL;
	}
}

/* ------------------------------------------------------------------ refresh + build */

static void refresh_cb(lv_timer_t* t) {
	(void)t;
	s_tick++;
	s_now_ms = dash_now_ms();
	dash_state_snapshot(&s_snap, s_now_ms);
	splash_tick();

	/*
	 * The RPM bar moves at 40 Hz. Digits, colours and the other pages refresh at 10 Hz:
	 * faster is unreadable and only costs rendering time.
	 */
	const bool slow = (s_tick % 4) == 0;
	const uint32_t page = lv_tabview_get_tab_active(s_tabview);

	if (page < USER_PAGES) {
		/*
		 * Edit mode: values refresh once a second and the rev bar stands still, so dragging
		 * gets the CPU (13 FPS with live values, measured 2026-12-04).
		 */
		if (!s_editing) {
			update_grid((int)page, slow);
		} else if (s_tick % 40 == 0) {
			update_grid((int)page, true);
		}
	}
	if (!slow) {
		return;
	}

	update_status_bar();
	update_button_bar();
	if (page == PAGE_DIAG) {
		update_diag();
	}
}

static lv_obj_t* add_page(const char* name) {
	lv_obj_t* p = lv_tabview_add_tab(s_tabview, name);
	lv_obj_set_style_pad_all(p, 0, 0);
	lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
	return p;
}

static lv_timer_t* s_refresh;

static void ui_build(bool splash) {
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

	for (int p = 0; p < USER_PAGES; p++) {
		create_grid(p, add_page(page_name(p)));
	}
	create_diag(add_page("DIAG"));

	create_status_bar(scr);
	create_edit_bar(scr);
	create_button_bar(scr);

	/* 40 Hz: the panel itself tops out near 39 Hz (16 MHz pixel clock, 820 x 500 total). */
	s_refresh = lv_timer_create(refresh_cb, 25, NULL);

	/* hidden by default: it sat on the 6th bottom-bar button. DIAG > Afficher FPS. */
	fps_set_visible(false);

	if (splash) {
		splash_create();
	}
}

void ui_create(void) {
	ui_build(true);
}

/* Language change: everything is rebuilt from scratch (texts are set when objects are created). */
static void relang_async(void* ud) {
	(void)ud;
	lv_timer_delete(s_refresh);
	lv_obj_clean(lv_layer_top()); /* an open panel or keyboard */
	s_modal = NULL;
	s_kb_layer = NULL;
	s_kb_ta = NULL;
	lv_obj_clean(lv_screen_active());
	memset(s_grids, 0, sizeof(s_grids));
	memset(s_tabs, 0, sizeof(s_tabs));
	s_editing = false;
	s_fps_shown = false;
	ui_build(false);
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	update_status_bar();
}

