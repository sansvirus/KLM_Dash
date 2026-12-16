/*
 * KLM PC link task: reads "@KLM:" lines on the console UART (UART0, the USB-UART bridge) and
 * answers KLM Studio. Protocol: components/klm_pclink; request handling: pc_link_server.c.
 */
#include "pc_link.h"

#include <string.h>

#include "board.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pc_link_server.h"
#include "sdkconfig.h"
#include "ui.h"

#if CONFIG_IDF_TARGET_ESP32S3
#include "soc/rtc_cntl_reg.h"
#endif

static const char* TAG = "pc_link";

#define PCL_UART CONFIG_ESP_CONSOLE_UART_NUM

/* Same names as the CI matrix and the release assets (klm-dash-<id>.bin): KLM Studio picks the
 * firmware update from this id. */
#if CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B && CONFIG_ESP32P4_SELECTS_REV_LESS_V3
#define BOARD_ID "waveshare_p4_rev1"
#elif CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B
#define BOARD_ID "waveshare_p4"
#elif CONFIG_KLM_BOARD_GUITION_JC8048W550
#define BOARD_ID "guition"
#else
#define BOARD_ID "waveshare"
#endif

static void pf_snapshot(dash_settings_t* out) {
	lvgl_port_lock(0);
	*out = *settings();
	lvgl_port_unlock();
}

static pcl_status_t pf_apply(const dash_settings_t* s) {
	lvgl_port_lock(0);
	const bool ok = ui_replace_settings(s);
	lvgl_port_unlock();
	if (!ok) {
		return PCL_ERR_BUSY;
	}
	settings_save(s); /* NVS write outside the LVGL lock: the UI keeps running */
	ESP_LOGI(TAG, "settings replaced by KLM Studio");
	return PCL_OK;
}

static void pf_reboot(int mode) {
	vTaskDelay(pdMS_TO_TICKS(100)); /* let the reply leave the UART FIFO */
#if CONFIG_IDF_TARGET_ESP32S3
	if (mode == 1) {
		/* next reset boots the ROM serial loader, as if BOOT were held */
		REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
	}
#else
	(void)mode; /* P4: KLM Studio uses the DTR/RTS auto-reset of the USB-UART bridge */
#endif
	esp_restart();
}

static pcs_platform_t s_pf = {
	.snapshot = pf_snapshot,
	.apply = pf_apply,
	.reboot = pf_reboot,
	.board_id = BOARD_ID,
	.fw_version = "",
	.lcd_w = BOARD_LCD_H_RES,
	.lcd_h = BOARD_LCD_V_RES,
};

static void pc_link_task(void* arg) {
	(void)arg;
	static char line[PCL_MAX_LINE + 8];
	static char out[PCL_MAX_LINE];
	static pcl_packet_t req, rep;
	size_t n = 0;
	bool overflow = false;
	for (;;) {
		uint8_t c;
		if (uart_read_bytes(PCL_UART, &c, 1, portMAX_DELAY) != 1) {
			continue;
		}
		if (c != '\n') {
			if (n < sizeof(line) - 1) {
				line[n++] = (char)c;
			} else {
				overflow = true; /* not one of ours: drop until the end of the line */
			}
			continue;
		}
		line[n] = 0;
		const bool usable = !overflow && n > 5;
		n = 0;
		overflow = false;
		if (usable) {
			/* wireless link settings: "klr ..." lines, answered with one "KLR {json}" line */
			bool reboot_radio = false;
			if (radio_link_console(line, out, sizeof(out), &reboot_radio)) {
				uart_write_bytes(PCL_UART, out, strlen(out));
				uart_wait_tx_done(PCL_UART, pdMS_TO_TICKS(200));
				if (reboot_radio) {
					esp_restart();
				}
				continue;
			}
		}
		if (!usable || !pcl_decode_line(line, &req)) {
			continue;
		}
		int reboot = -1;
		if (pcs_handle(&req, &rep, &reboot)) {
			const size_t len = pcl_encode_line(&rep, out, sizeof(out));
			if (len) {
				uart_write_bytes(PCL_UART, out, len);
				uart_wait_tx_done(PCL_UART, pdMS_TO_TICKS(200));
			}
		}
		if (reboot >= 0) {
			pf_reboot(reboot);
		}
	}
}

void pc_link_start(void) {
	s_pf.fw_version = esp_app_get_description()->version;
	pcs_init(&s_pf);
	/* The console UART gets a driver so that it can receive; the log keeps working through it. */
	if (!uart_is_driver_installed(PCL_UART)) {
		ESP_ERROR_CHECK(uart_driver_install(PCL_UART, 2048, 0, 0, NULL, 0));
	}
	uart_vfs_dev_use_driver(PCL_UART);
	xTaskCreate(pc_link_task, "pc_link", 6 * 1024, NULL, 3, NULL);
	ESP_LOGI(TAG, "KLM Studio link on UART%d (proto %d)", PCL_UART, PCL_PROTO_VERSION);
}
