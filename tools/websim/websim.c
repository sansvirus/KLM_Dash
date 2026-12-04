/*
 * Browser simulator: the real main/ui.c (and settings, actions, channels, demo data) built to
 * WebAssembly with LVGL 9.2.2. The page (index.html) calls sim_tick() every frame with the elapsed
 * time, copies the framebuffer to a canvas when sim_frame_ready(), and forwards the pointer with
 * sim_touch(). Settings are kept in memory and can be saved by the page (sim_settings_*).
 */
#include <stdio.h>
#include "ui.c"

unsigned char g_nvs_blob[65536];
size_t g_nvs_len;
int64_t g_fake_us;

#define W BOARD_LCD_H_RES
#define H BOARD_LCD_V_RES
static uint32_t s_fb[W * H];
static uint32_t s_draw_buf[W * H / 4];
static int s_frame_ready;
static int32_t s_tx, s_ty;
static int s_pressed;

static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
	const uint32_t* p = (const uint32_t*)px;
	for (int y = a->y1; y <= a->y2; y++) {
		for (int x = a->x1; x <= a->x2; x++) {
			const uint32_t c = *p++; /* XRGB8888 -> RGBA bytes for the canvas (little endian: ABGR word) */
			s_fb[y * W + x] = 0xFF000000u | ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
		}
	}
	if (lv_display_flush_is_last(d)) {
		s_frame_ready = 1;
	}
	lv_display_flush_ready(d);
}

static void touch_cb(lv_indev_t* indev, lv_indev_data_t* data) {
	(void)indev;
	data->point.x = s_tx;
	data->point.y = s_ty;
	data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static uint32_t tick_cb(void) {
	return (uint32_t)(g_fake_us / 1000);
}

__attribute__((export_name("sim_width"))) int sim_width(void) { return W; }
__attribute__((export_name("sim_height"))) int sim_height(void) { return H; }
__attribute__((export_name("sim_fb"))) uint32_t* sim_fb(void) { return s_fb; }

__attribute__((export_name("sim_frame_ready"))) int sim_frame_ready(void) {
	const int r = s_frame_ready;
	s_frame_ready = 0;
	return r;
}

__attribute__((export_name("sim_touch"))) void sim_touch(int x, int y, int pressed) {
	s_tx = x;
	s_ty = y;
	s_pressed = pressed;
}

/* Advances the clock by `ms` and runs LVGL (timers, animations, input, rendering). */
__attribute__((export_name("sim_tick"))) void sim_tick(int ms) {
	if (ms > 100) ms = 100; /* tab in background: do not jump */
	while (ms > 0) {
		const int step = ms > 5 ? 5 : ms;
		g_fake_us += step * 1000;
		ms -= step;
		lv_timer_handler();
	}
}

/* Settings blob, so the page can keep the layout across reloads (browser storage). */
__attribute__((export_name("sim_settings_ptr"))) unsigned char* sim_settings_ptr(void) { return g_nvs_blob; }
__attribute__((export_name("sim_settings_len"))) int sim_settings_len(void) { return (int)g_nvs_len; }
__attribute__((export_name("sim_settings_set_len"))) void sim_settings_set_len(int n) { g_nvs_len = (size_t)n; }

/* Call after an optional sim_settings_set_len() with a saved blob. */
__attribute__((export_name("sim_start"))) void sim_start(void) {
	g_fake_us = 1000000;
	lv_init();
	lv_tick_set_cb(tick_cb);
	lv_display_t* d = lv_display_create(W, H);
	lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
	lv_display_set_buffers(d, s_draw_buf, NULL, sizeof(s_draw_buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(d, flush_cb);
	lv_indev_t* in = lv_indev_create();
	lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(in, touch_cb);

	settings_load(settings());
	settings()->demo = true; /* no ECU in a browser: animated demo values */
	dash_state_init();
	dash_state_set_demo(true);
	ui_create();
}
