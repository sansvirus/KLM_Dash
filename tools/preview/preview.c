/* Host preview: real ui.c rendered by LVGL 9.2.2 into a RAM framebuffer, saved as PPM. */
#include <stdio.h>
#include <time.h>
#include "ui.c"
#include "epic_can.h"
#include <stdlib.h>
#include "klm_pclink.h"
#include "pc_link_server.h"

unsigned char g_nvs_blob[65536];
size_t g_nvs_len;
int64_t g_fake_us;

#define W BOARD_LCD_H_RES
#define H BOARD_LCD_V_RES
/* RGB565 like the panels: gradients band exactly as on the real screen */
static uint16_t fb[W * H];
static uint16_t buf[W * H];

static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
	const uint16_t* p = (const uint16_t*)px;
	for (int y = a->y1; y <= a->y2; y++)
		for (int x = a->x1; x <= a->x2; x++)
			fb[y * W + x] = *p++;
	lv_display_flush_ready(d);
}

static uint32_t tick(void) { return (uint32_t)(g_fake_us / 1000); }

static void run(int ms) {
	for (int i = 0; i < ms / 5; i++) {
		g_fake_us += 5000;
		lv_timer_handler();
	}
}

/* A pretend epicEFI ECU on EPIC CAN: answers the dash's read requests like epic_handle_var_request()
   (hash echoed, float32 big endian on 0x720 + id), silent for names it does not have. */
static float fake_epic_value(const char* name, bool* known) {
	static const struct { const char* n; float v; } vals[] = {
		{ "RPMValue", 5480 }, { "MAPValue", 172 }, { "TPSValue", 64 }, { "throttlePedalPosition", 66 },
		{ "vehicleSpeedKph", 143 }, { "detectedGear", 3 }, { "lambdaValue", 0.82f }, { "lambdaValue2", 0.84f },
		{ "targetLambda", 0.80f }, { "ignitionAdvanceCyl1", 21.5f }, { "oilPressure", 410 },
		{ "lowFuelPressure", 380 }, { "VBatt", 13.9f }, { "boostboostControlTarget", 180 }, { "flexPercent", 0 },
		{ "fuelTankLevel", 58 }, { "rpmHardLimit", 7200 }, { "isLaunchCondition", 0 },
		{ "fuelPumpisFuelPumpOn", 1 }, { "hasCriticalError", 0 }, { "coolant", 88 }, { "intake", 36 },
		{ "oilTemp", 104 }, { "fuelTemp", 29 }, { "ambientTemp", 18 }, { "auxTemp1", 55 },
		{ "internalMcuTemperature", 41 }, { "egt1", 812 }, { "egt2", 798 }, { "egt3", 821 }, { "egt4", 805 },
	};
	for (size_t i = 0; i < sizeof(vals) / sizeof(vals[0]); i++) {
		if (strcmp(vals[i].n, name) == 0) {
			*known = true;
			return vals[i].v;
		}
	}
	*known = false; /* auxTemp2, egt5..8: this pretend ECU has no such variable */
	return 0;
}

static void run_epic_ecu(int ms) {
	for (int t = 0; t < ms; t += 5) {
		uint32_t ids[4];
		uint8_t req[4][8];
		const int n = dash_state_epic_requests(dash_now_ms(), ids, req, 4);
		for (int i = 0; i < n; i++) {
			const int32_t h = (int32_t)((uint32_t)req[i][0] << 24 | (uint32_t)req[i][1] << 16 | (uint32_t)req[i][2] << 8 | req[i][3]);
			for (int k = 0; k < epic_var_count(); k++) {
				bool known;
				const float v = fake_epic_value(epic_var_at(k)->name, &known);
				if (epic_var_at(k)->hash != h || !known) continue;
				uint32_t bits;
				memcpy(&bits, &v, 4);
				uint8_t d[8] = { req[i][0], req[i][1], req[i][2], req[i][3],
					(uint8_t)(bits >> 24), (uint8_t)(bits >> 16), (uint8_t)(bits >> 8), (uint8_t)bits };
				dash_state_on_frame(KLM_DEFAULT_BASE_ID, ids[i] + 0x20, d, 8, dash_now_ms());
			}
		}
		run(5);
	}
}

static void save(const char* name) {
	lv_obj_invalidate(lv_screen_active());
	lv_obj_invalidate(lv_layer_top());
	lv_refr_now(NULL);
	FILE* f = fopen(name, "wb");
	fprintf(f, "P6 %d %d 255\n", W, H);
	for (int i = 0; i < W * H; i++) {
		const uint16_t v = fb[i];
		unsigned char c[3] = { (unsigned char)(((v >> 11) & 0x1F) * 255 / 31), (unsigned char)(((v >> 5) & 0x3F) * 255 / 63), (unsigned char)((v & 0x1F) * 255 / 31) };
		fwrite(c, 1, 3, f);
	}
	fclose(f);
}

/* CPU time of `n` full redraws of the screen, in ms per frame. */
static double bench_full(int n) {
	clock_t t0 = clock();
	for (int i = 0; i < n; i++) {
		lv_obj_invalidate(lv_screen_active());
		lv_refr_now(NULL);
	}
	return 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC / n;
}

/* CPU time of `ms` of live demo (40 Hz refresh: rev bar + changing values), in ms per second. */
static double bench_live(int ms) {
	clock_t t0 = clock();
	run(ms);
	return 1000.0 * (double)(clock() - t0) / CLOCKS_PER_SEC / (ms / 1000.0);
}

static void style_toggle(void) {
	settings()->flat_style = settings()->flat_style == STYLE_RELIEF ? STYLE_FLAT : STYLE_RELIEF;
	for (int i = 0; i < PAGE_COUNT; i++) gloss_show(s_tabs[i].gloss, relief_on());
	for (int i = 0; i < BAR_SLOTS; i++) gloss_show(s_bar[i].gloss, relief_on());
	rebuild_all_grids();
}

int main(void) {
	g_fake_us = 12345678;
	lv_init();
	lv_tick_set_cb(tick);
	lv_display_t* d = lv_display_create(W, H);
	lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
	lv_display_set_buffers(d, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(d, flush);

	settings_load(settings());
	/* KLMDASH=file.klmdash: start from a KLM Studio page file, as if sent to the screen */
	const char* klmdash = getenv("KLMDASH");
	if (klmdash) {
		static uint8_t fb_file[PCL_SETTINGS_MAX_BYTES];
		static pcl_settings_t w;
		FILE* kf = fopen(klmdash, "rb");
		const size_t n = kf ? fread(fb_file, 1, sizeof(fb_file), kf) : 0;
		if (kf) fclose(kf);
		if (!pcl_settings_decode(fb_file, n, &w)) {
			fprintf(stderr, "%s: not a .klmdash\n", klmdash);
			return 1;
		}
		dash_settings_t base = *settings();
		pcs_from_wire(&w, &base, settings());
		settings_apply_units(settings());
	}
	settings()->demo = true;
	dash_state_init();
	dash_state_set_demo(true);
	ui_create();
	if (getenv("BENCH_GAUGES_ONLY")) { /* profiling: the gauges page in the dark style, live demo only */
		run(3000);
		settings_preset_gauges(settings(), 2);
		settings()->flat_style = STYLE_DARK;
		rebuild_all_grids();
		lv_tabview_set_active(s_tabview, 2, LV_ANIM_OFF);
		run(500);
		printf("live %.1f ms CPU/s\n", bench_live(5000));
		return 0;
	}
	run(250);
	save("boot_fadein.ppm");
	run(650);
	save("boot.ppm");
	run(2100);

	char name[64];
	for (int p = 0; p < USER_PAGES; p++) {
		lv_tabview_set_active(s_tabview, p, LV_ANIM_OFF);
		update_status_bar();
		run(1200);
		snprintf(name, sizeof(name), "page%d.ppm", p + 1);
		save(name);
	}
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	update_status_bar();
	run(600);
	save("diag.ppm");
	/* edit mode on MODES, then the page panel, then a renamed tab */
	lv_tabview_set_active(s_tabview, 1, LV_ANIM_OFF);
	enter_edit();
	run(1200);
	save("edit.ppm");
	page_panel_cb(NULL);
	run(300);
	save("panel.ppm");
	page_rename_cb(NULL);
	run(300);
	save("rename.ppm");
	kb_close();
	page_name_done("ALS/TC");
	exit_edit_cb(NULL);
	run(300);
	/* status tile chooser on CRUISE */
	lv_tabview_set_active(s_tabview, 4, LV_ANIM_OFF);
	enter_edit();
	run(500);
	open_item_panel(0);
	run(300);
	save("status_panel.ppm");
	modal_close();
	exit_edit_cb(NULL);
	/* value tile with a corner dot: COURSE "Eau" (item 4) gets "Ventilo 1" */
	lv_tabview_set_active(s_tabview, 0, LV_ANIM_OFF);
	enter_edit();
	run(500);
	open_item_panel(4);
	run(200);
	panel_led_mode_cb(NULL);
	run(200);
	save("led_panel.ppm");
	s_panel_item.led = IND_FAN1;
	panel_ok_cb(NULL);
	s_panel_item.led = 0;
	open_item_panel(2);
	s_panel_item.led = IND_PUMP;
	panel_ok_cb(NULL);
	exit_edit_cb(NULL);
	run(1500);
	save("led_tiles.ppm");
	lv_tabview_set_active(s_tabview, 1, LV_ANIM_OFF);
	update_status_bar();
	run(1200);
	save("renamed.ppm");

	/* Speeduino mode: demo off, frames encoded as Speeduino's comms_CAN.cpp DashMessage() does
	   (6420 rpm, MAP 185 kPa, TPS 78.5 %, fuel 43 psi, oil 65 psi, advance 24, AFR 12.5 / 12.8,
	   187 km/h gear 4, 13.8 V, CLT 92, IAT 41 C) */
	settings()->ecu_proto = ECU_PROTO_SPEEDUINO;
	dash_state_set_demo(false);
	dash_state_set_protocol(ECU_PROTO_SPEEDUINO);
	{
		static const struct { uint32_t id; uint8_t d[8]; } spd[] = {
			{ 0x360, { 0x19, 0x14, 0x07, 0x3A, 0x03, 0x11, 0, 0 } },
			{ 0x361, { 0x0F, 0x89, 0x15, 0x76, 0, 0, 0, 0 } },
			{ 0x362, { 0, 40, 0, 0, 0x00, 0xF0, 0, 0 } },
			{ 0x368, { 0x03, 0x52, 0x03, 0x66, 0, 0, 0, 0 } },
			{ 0x370, { 0x07, 0x4E, 0, 4, 0, 0, 0, 0 } },
			{ 0x372, { 0, 138, 0, 0, 0x07, 0xD0, 0x03, 0xD4 } },
			{ 0x3E0, { 0x0E, 0x42, 0x0C, 0x44, 0x0C, 0x08, 0, 0 } },
		};
		for (int k = 0; k < 40; k++) { /* keep the link alive while rendering */
			for (size_t i = 0; i < sizeof(spd) / sizeof(spd[0]); i++) {
				dash_state_on_frame(KLM_DEFAULT_BASE_ID, spd[i].id, spd[i].d, 8, dash_now_ms());
			}
			run(25);
		}
		lv_tabview_set_active(s_tabview, 0, LV_ANIM_OFF);
		update_status_bar();
		run(200);
		for (size_t i = 0; i < sizeof(spd) / sizeof(spd[0]); i++) {
			dash_state_on_frame(KLM_DEFAULT_BASE_ID, spd[i].id, spd[i].d, 8, dash_now_ms());
		}
		run(150);
		save("speeduino_course.ppm");
		lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
		update_status_bar();
		lv_obj_remove_state(demo_switch, LV_STATE_CHECKED); /* as if switched off by hand */
		for (size_t i = 0; i < sizeof(spd) / sizeof(spd[0]); i++) {
			dash_state_on_frame(KLM_DEFAULT_BASE_ID, spd[i].id, spd[i].d, 8, dash_now_ms());
		}
		run(200);
		save("speeduino_diag.ppm");
	}
	/* EPIC CAN mode: the pretend epicEFI above, COURSE and DIAG (variables received / missing) */
	settings()->ecu_proto = ECU_PROTO_EPIC;
	dash_state_set_protocol(ECU_PROTO_EPIC);
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	rebuild_all_grids();
	epic_id_refresh();
	run_epic_ecu(12000); /* long enough for the missing names to be given up on */
	lv_tabview_set_active(s_tabview, 0, LV_ANIM_OFF);
	update_status_bar();
	run_epic_ecu(300);
	save("epic_course.ppm");
	lv_tabview_set_active(s_tabview, 3, LV_ANIM_OFF);
	update_status_bar();
	run_epic_ecu(300);
	save("epic_egt.ppm");
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	update_status_bar();
	run_epic_ecu(300);
	save("epic_diag.ppm");

	settings()->ecu_proto = ECU_PROTO_KLM;
	dash_state_set_protocol(ECU_PROTO_KLM);
	epic_id_refresh();
	dash_state_set_demo(true);

	/* round gauges model on TEMP, in the three styles, plus the "+ Jauge" chooser */
	settings_preset_gauges(settings(), 2);
	lv_tabview_set_active(s_tabview, 2, LV_ANIM_OFF);
	update_status_bar();
	static const char* const style_files[3] = { "gauges_relief.ppm", "gauges_flat.ppm", "gauges_dark.ppm" };
	for (int st = 2; st >= 0; st--) {
		settings()->flat_style = (uint8_t)st;
		for (int i = 0; i < PAGE_COUNT; i++) gloss_show(s_tabs[i].gloss, relief_on());
		for (int i = 0; i < BAR_SLOTS; i++) gloss_show(s_bar[i].gloss, relief_on());
		rebuild_all_grids();
		run(1500);
		save(style_files[st]);
		if (st == 2) {
			/* the shift lights flash at the limiter: one frame later shows the other phase */
			run(105);
			save("gauges_dark_b.ppm");
		}
	}
	settings()->flat_style = STYLE_DARK;
	rebuild_all_grids();
	enter_edit();
	run(400);
	add_gauge_cb(NULL);
	run(300);
	save("add_gauge.ppm");
	modal_close();
	open_item_panel(1);
	run(300);
	save("dial_panel.ppm");
	modal_close();
	exit_edit_cb(NULL);
	settings()->flat_style = STYLE_RELIEF;
	rebuild_all_grids();

	/* English: DIAG button, then a page, DIAG and the item panel */
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	lang_cb(NULL);
	run(600);
	save("en_diag.ppm");
	lv_tabview_set_active(s_tabview, 0, LV_ANIM_OFF);
	update_status_bar();
	run(1200);
	save("en_page1.ppm");
	lv_tabview_set_active(s_tabview, 2, LV_ANIM_OFF);
	update_status_bar();
	run(1200);
	save("en_gauges.ppm");
	enter_edit();
	run(400);
	page_panel_cb(NULL);
	run(300);
	save("en_page_panel.ppm");
	modal_close();
	open_item_panel(1);
	run(300);
	save("en_dial_panel.ppm");
	modal_close();
	exit_edit_cb(NULL);
	lv_tabview_set_active(s_tabview, PAGE_DIAG, LV_ANIM_OFF);
	lang_cb(NULL); /* back to French */
	run(600);
	save("fr_diag_again.ppm");

	/* relief vs flat on COURSE (same frames, same CPU): a ratio, not ESP32 milliseconds */
	lv_tabview_set_active(s_tabview, 0, LV_ANIM_OFF);
	run(500);
	for (int round = 0; round < 2; round++) {
		const char* name = relief_on() ? "relief" : "plat";
		bench_full(20);
		const double full = bench_full(200);
		const double live = bench_live(20000);
		printf("BENCH %-6s plein ecran %.3f ms/image   demo en direct %.1f ms CPU par seconde\n", name, full, live);
		save(relief_on() ? "course_relief.ppm" : "course_plat.ppm");
		style_toggle();
		run(500);
	}
	/* the gauges model (TEMP, set up above) in the dark style: same measure */
	settings()->flat_style = STYLE_DARK;
	for (int i = 0; i < PAGE_COUNT; i++) gloss_show(s_tabs[i].gloss, false);
	for (int i = 0; i < BAR_SLOTS; i++) gloss_show(s_bar[i].gloss, false);
	rebuild_all_grids();
	lv_tabview_set_active(s_tabview, 2, LV_ANIM_OFF);
	run(500);
	bench_full(20);
	{
		const double full = bench_full(200);
		const double live = bench_live(20000);
		printf("BENCH cadrans plein ecran %.3f ms/image   demo en direct %.1f ms CPU par seconde\n", full, live);
	}
	return 0;
}
