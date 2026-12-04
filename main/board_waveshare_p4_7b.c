/*
 * Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510), 7in 1024x600 MIPI-DSI.
 *
 * Sources (2026-12-04), nothing here is guessed:
 *   - BSP waveshare/esp32_p4_wifi6_touch_lcd_7b 3.0.2 (github.com/waveshareteam/Waveshare-ESP32-components,
 *     bsp/esp32_p4_wifi6_touch_lcd_7b): EK79007 panel, 2 DSI lanes at 1000 Mbit/s, DPHY on LDO_VO3 at
 *     2500 mV, LCD reset GPIO33, backlight GPIO32 (LEDC, inverted), I2C SDA 7 / SCL 8, GT911 at 0x5D or
 *     0x14 with no INT / RST line, touch mirrored on X and Y.
 *   - Example 14_twai_transmit (github.com/waveshareteam/ESP32-P4-WIFI6-Touch-LCD-7B): on-board TJA1051,
 *     TX GPIO22, RX GPIO21 (BOARD_CAN_* in board.h).
 * We only take the panel + touch part of the BSP: it would also pull LVGL 9.5, its own LVGL adapter,
 * audio and USB.
 */

#include "board.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_lcd_ek79007.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"

static const char* TAG = "board";

#define I2C_SDA_GPIO 7
#define I2C_SCL_GPIO 8
#define LCD_RST_GPIO 33
#define LCD_BL_GPIO 32
#define LCD_BL_LEDC_CH LEDC_CHANNEL_0
#define LCD_BL_LEDC_TIMER LEDC_TIMER_1

#define DSI_LANES 2
#define DSI_LANE_MBPS 1000
#define DSI_PHY_LDO_CHAN 3   /* LDO_VO3 feeds VDD_MIPI_DPHY */
#define DSI_PHY_LDO_MV 2500

static i2c_master_bus_handle_t s_i2c_bus;

static esp_err_t backlight_init(void) {
	const ledc_timer_config_t timer = {
		.speed_mode = LEDC_LOW_SPEED_MODE,
		.duty_resolution = LEDC_TIMER_10_BIT,
		.timer_num = LCD_BL_LEDC_TIMER,
		.freq_hz = 5000,
		.clk_cfg = LEDC_AUTO_CLK,
	};
	ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
	const ledc_channel_config_t ch = {
		.gpio_num = LCD_BL_GPIO,
		.speed_mode = LEDC_LOW_SPEED_MODE,
		.channel = LCD_BL_LEDC_CH,
		.intr_type = LEDC_INTR_DISABLE,
		.timer_sel = LCD_BL_LEDC_TIMER,
		.duty = 0,
		.hpoint = 0,
		.flags = { .output_invert = 1 }, /* as in the BSP: duty 1023 = full brightness */
	};
	return ledc_channel_config(&ch);
}

esp_err_t board_set_backlight(bool on) {
	ESP_RETURN_ON_ERROR(ledc_set_duty(LEDC_LOW_SPEED_MODE, LCD_BL_LEDC_CH, on ? 1023 : 0), TAG, "duty");
	return ledc_update_duty(LEDC_LOW_SPEED_MODE, LCD_BL_LEDC_CH);
}

static esp_err_t lcd_init(esp_lcd_panel_handle_t* out) {
	/* DPHY power: from "no power" to "shutdown" state, before the DSI bus is created */
	static esp_ldo_channel_handle_t phy_ldo;
	const esp_ldo_channel_config_t ldo_cfg = { .chan_id = DSI_PHY_LDO_CHAN, .voltage_mv = DSI_PHY_LDO_MV };
	ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo_cfg, &phy_ldo), TAG, "DPHY LDO");

	esp_lcd_dsi_bus_handle_t bus;
	const esp_lcd_dsi_bus_config_t bus_cfg = {
		.bus_id = 0,
		.num_data_lanes = DSI_LANES,
		.phy_clk_src = 0, /* IDF picks the right source for the silicon revision built for */
		.lane_bit_rate_mbps = DSI_LANE_MBPS,
	};
	ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus_cfg, &bus), TAG, "DSI bus");

	esp_lcd_panel_io_handle_t io;
	const esp_lcd_dbi_io_config_t dbi_cfg = { .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
	ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &dbi_cfg, &io), TAG, "DBI io");

	/* 1024x600 at 60 Hz, 52 MHz DPI clock. Two frame buffers: esp_lvgl_port draws into them directly
	 * (avoid_tearing) and swaps on vsync. */
	esp_lcd_dpi_panel_config_t dpi_cfg = EK79007_1024_600_PANEL_60HZ_CONFIG(LCD_COLOR_PIXEL_FORMAT_RGB565);
	dpi_cfg.num_fbs = 2;
	ek79007_vendor_config_t vendor = {
		.mipi_config = { .dsi_bus = bus, .dpi_config = &dpi_cfg },
	};
	const esp_lcd_panel_dev_config_t dev_cfg = {
		.bits_per_pixel = 16,
		.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
		.reset_gpio_num = LCD_RST_GPIO,
		.vendor_config = &vendor,
	};
	ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ek79007(io, &dev_cfg, out), TAG, "EK79007");
	ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*out), TAG, "panel reset");
	return esp_lcd_panel_init(*out);
}

static esp_err_t touch_init(esp_lcd_touch_handle_t* out) {
	esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
	if (i2c_master_probe(s_i2c_bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 100) != ESP_OK) {
		if (i2c_master_probe(s_i2c_bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP, 100) != ESP_OK) {
			return ESP_ERR_NOT_FOUND;
		}
		io_cfg.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
	}
	io_cfg.scl_speed_hz = BOARD_I2C_FREQ_HZ;
	esp_lcd_panel_io_handle_t io;
	ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c_bus, &io_cfg, &io), TAG, "touch io");
	const esp_lcd_touch_config_t tp_cfg = {
		.x_max = BOARD_LCD_H_RES,
		.y_max = BOARD_LCD_V_RES,
		.rst_gpio_num = GPIO_NUM_NC,
		.int_gpio_num = GPIO_NUM_NC,
		.flags = { .swap_xy = 0, .mirror_x = 1, .mirror_y = 1 }, /* BSP default for this panel */
	};
	return esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, out);
}

esp_err_t board_init(board_t* board) {
	board->panel = NULL;
	board->touch = NULL;

	ESP_RETURN_ON_ERROR(backlight_init(), TAG, "backlight");
	ESP_RETURN_ON_ERROR(lcd_init(&board->panel), TAG, "lcd");

	ESP_RETURN_ON_ERROR(board_common_i2c(I2C_SDA_GPIO, I2C_SCL_GPIO, &s_i2c_bus), TAG, "i2c");
	if (touch_init(&board->touch) != ESP_OK) {
		ESP_LOGW(TAG, "GT911 not found at 0x5D or 0x14, running without touch");
		board->touch = NULL;
	}

	ESP_RETURN_ON_ERROR(board_set_backlight(true), TAG, "backlight on");
	ESP_LOGI(TAG, "%s up: %dx%d MIPI-DSI, touch %s", BOARD_NAME, BOARD_LCD_H_RES, BOARD_LCD_V_RES,
		board->touch ? "OK" : "absent");
	return ESP_OK;
}
