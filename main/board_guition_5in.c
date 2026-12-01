/*
 * Guition JC8048W550, 5in 800x480.
 *
 * Panel pins and timings: Arduino_GFX discussion #532 and the ESPHome hardware file
 * agillis/esphome-modular-lvgl-buttons hardware/guition-esp32-jc8048w550.yaml (agree):
 *   DE 40, HSYNC 39, VSYNC 41, PCLK 42, 16 MHz, PCLK inverted, 4/8/8 and 4/8/8
 *   R0-R4 45 48 47 21 14, G0-G5 5 6 7 15 16 4, B0-B4 8 3 46 9 1
 * Backlight GPIO2. GT911 at 0x5D on I2C SDA 19 / SCL 20, no INT or RST wired.
 * No CAN transceiver on board: CAN TX/RX on connector P4 (GPIO17 / GPIO18).
 */

#include "board.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"

static const char* TAG = "guition";

#define BACKLIGHT_GPIO 2
#define I2C_SDA_GPIO 19
#define I2C_SCL_GPIO 20

static i2c_master_bus_handle_t s_i2c_bus;

esp_err_t board_set_backlight(bool on) {
	return gpio_set_level(BACKLIGHT_GPIO, on ? 1 : 0);
}

esp_err_t board_init(board_t* board) {
	board->panel = NULL;
	board->touch = NULL;

	gpio_config_t bl = {
		.pin_bit_mask = 1ULL << BACKLIGHT_GPIO,
		.mode = GPIO_MODE_OUTPUT,
	};
	ESP_RETURN_ON_ERROR(gpio_config(&bl), TAG, "backlight");
	board_set_backlight(false);

	static const board_rgb_pins_t pins = {
		.hsync = 39, .vsync = 41, .de = 40, .pclk = 42,
		.data = {
			8, 3, 46, 9, 1,      /* B0-B4 */
			5, 6, 7, 15, 16, 4,  /* G0-G5 */
			45, 48, 47, 21, 14,  /* R0-R4 */
		},
		.pclk_hz = 16 * 1000 * 1000,
		.hsync_pulse = 4, .hsync_back = 8, .hsync_front = 8,
		.vsync_pulse = 4, .vsync_back = 8, .vsync_front = 8,
		.pclk_active_neg = true,
	};
	ESP_RETURN_ON_ERROR(board_common_lcd(&pins, &board->panel), TAG, "lcd");
	board_set_backlight(true);

	ESP_RETURN_ON_ERROR(board_common_i2c(I2C_SDA_GPIO, I2C_SCL_GPIO, &s_i2c_bus), TAG, "i2c");
	if (board_common_touch(s_i2c_bus, GPIO_NUM_NC, &board->touch) != ESP_OK) {
		ESP_LOGW(TAG, "GT911 not found, running without touch");
		board->touch = NULL;
	}
	return ESP_OK;
}
