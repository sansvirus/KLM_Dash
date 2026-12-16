/*
 * KLM Dash firmware: Waveshare ESP32-S3-Touch-LCD-7, Guition JC8048W550, Waveshare ESP32-P4-WIFI6-Touch-LCD-7B.
 * Talks the KL Motorsport dash CAN protocol to an epicEFI ECU (klm_dash.md in sansvirus/epicefi_fw).
 */

#include "board.h"
#include "can_link.h"
#include "radio_link.h"
#include "dash_state.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "klm_protocol.h"
#include "nvs_flash.h"
#include "pc_link.h"
#include "settings.h"
#include "ui.h"

static const char* TAG = "klm_dash";

static lv_display_t* start_lvgl(const board_t* board) {
	lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
	/*
	 * The port's default stack overflowed (taskLVGL, seen on the Guition 2026-12-01): the UI
	 * refresh, the tile editor and the sysmon overlay all run on this task.
	 */
	port_cfg.task_stack = 16 * 1024;
	ESP_ERROR_CHECK(lvgl_port_init(&port_cfg));

	const lvgl_port_display_cfg_t disp_cfg = {
		.panel_handle = board->panel,
		.buffer_size = BOARD_LCD_H_RES * BOARD_LCD_V_RES,
		.double_buffer = true,
		.hres = BOARD_LCD_H_RES,
		.vres = BOARD_LCD_V_RES,
		.monochrome = false,
		.color_format = LV_COLOR_FORMAT_RGB565,
		.rotation = {
			.swap_xy = false,
			.mirror_x = false,
			.mirror_y = false,
		},
		.flags = {
			.buff_dma = false,
			.buff_spiram = true,
			.swap_bytes = false,
			.full_refresh = false,
			.direct_mode = true,
		},
	};
#if CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B
	/* MIPI-DSI: LVGL draws straight into the panel's two frame buffers, swapped on vsync */
	const lvgl_port_display_dsi_cfg_t dsi_cfg = {
		.flags = {
			.avoid_tearing = true,
		},
	};
	lv_display_t* disp = lvgl_port_add_disp_dsi(&disp_cfg, &dsi_cfg);
#else
	const lvgl_port_display_rgb_cfg_t rgb_cfg = {
		.flags = {
			.bb_mode = true,
			.avoid_tearing = true,
		},
	};
	lv_display_t* disp = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_cfg);
#endif

	if (board->touch) {
		const lvgl_port_touch_cfg_t touch_cfg = {
			.disp = disp,
			.handle = board->touch,
		};
		lvgl_port_add_touch(&touch_cfg);
	}
	return disp;
}

void app_main(void) {
	ESP_LOGI(TAG, "KLM Dash on %s, protocol %d.%d", BOARD_NAME, KLM_PROTOCOL_MAJOR, KLM_PROTOCOL_MINOR);

	esp_err_t err = nvs_flash_init();
	if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
		ESP_ERROR_CHECK(nvs_flash_erase());
		err = nvs_flash_init();
	}
	ESP_ERROR_CHECK(err);
	settings_load(settings());

	dash_state_init();
	dash_state_set_demo(settings()->demo);
	dash_state_set_protocol(settings()->ecu_proto);

	board_t board;
	ESP_ERROR_CHECK(board_init(&board));

	start_lvgl(&board);
	if (lvgl_port_lock(0)) {
		ui_create();
		lvgl_port_unlock();
	}

	/* After board_init(): on the Waveshare the CH422G has switched GPIO19/20 from USB to CAN. */
	ESP_ERROR_CHECK(can_link_start(KLM_DEFAULT_BASE_ID));
	/* P4 only: ESP-NOW link through the on-board C6, if "klr set source=radio" was entered */
	if (radio_link_start(KLM_DEFAULT_BASE_ID) != ESP_OK) {
		ESP_LOGE("main", "radio link not started");
	}

	/* KLM Studio: page editing from a PC over the USB-UART port (after the UI exists). */
	pc_link_start();
}
