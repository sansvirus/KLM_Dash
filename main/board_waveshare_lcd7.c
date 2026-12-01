/*
 * Waveshare ESP32-S3-Touch-LCD-7 (SKU 27078), 7in 800x480.
 * Pins: https://docs.waveshare.com/ESP32-S3-Touch-LCD-7. Timings: NuttX board page (16 MHz, 4/8/8).
 */

#include "board.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* TAG = "board";

#define I2C_SDA_GPIO 8
#define I2C_SCL_GPIO 9
#define TOUCH_INT_GPIO 4

/*
 * CH422G: each function is its own I2C address rather than a register.
 *   0x24 = system parameters (bit0 IO_OE: IO0-7 as outputs)
 *   0x38 = write IO0-IO7 output levels
 * EXIO bits on this board: 1 TP_RST, 2 DISP (backlight), 3 LCD_RST, 4 SD_CS, 5 USB_SEL/CAN_SEL.
 */
#define CH422G_ADDR_SYSTEM 0x24
#define CH422G_ADDR_OUTPUT 0x38
#define EXIO_TP_RST (1u << 1)
#define EXIO_DISP (1u << 2)
#define EXIO_LCD_RST (1u << 3)
#define EXIO_SD_CS (1u << 4)
#define EXIO_CAN_SEL (1u << 5)

static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_ch422g_sys;
static i2c_master_dev_handle_t s_ch422g_out;
static uint8_t s_exio = EXIO_LCD_RST | EXIO_SD_CS | EXIO_CAN_SEL;

static esp_err_t ch422g_write_outputs(uint8_t value) {
	s_exio = value;
	return i2c_master_transmit(s_ch422g_out, &value, 1, 100);
}

static esp_err_t ch422g_init(void) {
	i2c_device_config_t dev = {
		.dev_addr_length = I2C_ADDR_BIT_LEN_7,
		.scl_speed_hz = BOARD_I2C_FREQ_HZ,
	};
	dev.device_address = CH422G_ADDR_SYSTEM;
	ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_i2c_bus, &dev, &s_ch422g_sys), TAG, "ch422g sys");
	dev.device_address = CH422G_ADDR_OUTPUT;
	ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_i2c_bus, &dev, &s_ch422g_out), TAG, "ch422g out");

	const uint8_t io_oe = 0x01;
	ESP_RETURN_ON_ERROR(i2c_master_transmit(s_ch422g_sys, &io_oe, 1, 100), TAG, "ch422g IO_OE");

	/*
	 * GT911 address strap: INT held low while reset is released selects 0x5D.
	 * Sequence from the Waveshare port: TP_RST low, INT low, then TP_RST high.
	 */
	gpio_config_t int_cfg = {
		.pin_bit_mask = 1ULL << TOUCH_INT_GPIO,
		.mode = GPIO_MODE_OUTPUT,
	};
	ESP_RETURN_ON_ERROR(gpio_config(&int_cfg), TAG, "touch int");

	ESP_RETURN_ON_ERROR(ch422g_write_outputs(EXIO_DISP | EXIO_LCD_RST | EXIO_SD_CS | EXIO_CAN_SEL), TAG, "exio");
	vTaskDelay(pdMS_TO_TICKS(100));
	gpio_set_level(TOUCH_INT_GPIO, 0);
	vTaskDelay(pdMS_TO_TICKS(100));
	ESP_RETURN_ON_ERROR(ch422g_write_outputs(s_exio | EXIO_TP_RST), TAG, "exio tp_rst");
	vTaskDelay(pdMS_TO_TICKS(200));

	gpio_reset_pin(TOUCH_INT_GPIO);
	return ESP_OK;
}

esp_err_t board_set_backlight(bool on) {
	return ch422g_write_outputs(on ? (s_exio | EXIO_DISP) : (s_exio & ~EXIO_DISP));
}

esp_err_t board_init(board_t* board) {
	board->panel = NULL;
	board->touch = NULL;

	ESP_RETURN_ON_ERROR(board_common_i2c(I2C_SDA_GPIO, I2C_SCL_GPIO, &s_i2c_bus), TAG, "i2c bus");
	ESP_RETURN_ON_ERROR(ch422g_init(), TAG, "ch422g");
	static const board_rgb_pins_t pins = {
		.hsync = 46, .vsync = 3, .de = 5, .pclk = 7,
		.data = {
			14, 38, 18, 17, 10,     /* B3-B7 */
			39, 0, 45, 48, 47, 21,  /* G2-G7 */
			1, 2, 42, 41, 40,       /* R3-R7 */
		},
		.pclk_hz = 16 * 1000 * 1000,
		.hsync_pulse = 4, .hsync_back = 8, .hsync_front = 8,
		.vsync_pulse = 4, .vsync_back = 8, .vsync_front = 8,
		.pclk_active_neg = true,
	};
	ESP_RETURN_ON_ERROR(board_common_lcd(&pins, &board->panel), TAG, "lcd");

	if (board_common_touch(s_i2c_bus, TOUCH_INT_GPIO, &board->touch) != ESP_OK) {
		ESP_LOGW(TAG, "GT911 not found, running without touch");
		board->touch = NULL;
	}
	return ESP_OK;
}
