#include "board.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* TAG = "board";

#define I2C_SDA_GPIO 8
#define I2C_SCL_GPIO 9
#define I2C_FREQ_HZ 400000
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
		.scl_speed_hz = I2C_FREQ_HZ,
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

static esp_err_t lcd_init(esp_lcd_panel_handle_t* out) {
	esp_lcd_rgb_panel_config_t cfg = {
		.clk_src = LCD_CLK_SRC_DEFAULT,
		.timings = {
			.pclk_hz = 16 * 1000 * 1000,
			.h_res = BOARD_LCD_H_RES,
			.v_res = BOARD_LCD_V_RES,
			.hsync_pulse_width = 4,
			.hsync_back_porch = 8,
			.hsync_front_porch = 8,
			.vsync_pulse_width = 4,
			.vsync_back_porch = 8,
			.vsync_front_porch = 8,
			.flags.pclk_active_neg = 1,
		},
		.data_width = 16,
		.bits_per_pixel = 16,
		.num_fbs = 2,
		.bounce_buffer_size_px = BOARD_LCD_H_RES * 10,
		.hsync_gpio_num = 46,
		.vsync_gpio_num = 3,
		.de_gpio_num = 5,
		.pclk_gpio_num = 7,
		.disp_gpio_num = -1,
		/* RGB565: data0-4 = B3-B7, data5-10 = G2-G7, data11-15 = R3-R7 */
		.data_gpio_nums = {
			14, 38, 18, 17, 10,
			39, 0, 45, 48, 47, 21,
			1, 2, 42, 41, 40,
		},
		.flags.fb_in_psram = 1,
	};

	ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, out), TAG, "rgb panel");
	ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*out), TAG, "panel reset");
	ESP_RETURN_ON_ERROR(esp_lcd_panel_init(*out), TAG, "panel init");
	return ESP_OK;
}

static esp_err_t touch_init(esp_lcd_touch_handle_t* out) {
	esp_lcd_panel_io_handle_t io = NULL;
	esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
	io_cfg.scl_speed_hz = I2C_FREQ_HZ;
	ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_i2c_bus, &io_cfg, &io), TAG, "touch io");

	esp_lcd_touch_config_t tp_cfg = {
		.x_max = BOARD_LCD_H_RES,
		.y_max = BOARD_LCD_V_RES,
		.rst_gpio_num = GPIO_NUM_NC, /* reset is on the CH422G, done in ch422g_init() */
		.int_gpio_num = TOUCH_INT_GPIO,
	};
	return esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, out);
}

esp_err_t board_init(board_t* board) {
	board->panel = NULL;
	board->touch = NULL;

	i2c_master_bus_config_t bus_cfg = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = I2C_SDA_GPIO,
		.scl_io_num = I2C_SCL_GPIO,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
		.flags.enable_internal_pullup = true,
	};
	ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_i2c_bus), TAG, "i2c bus");
	ESP_RETURN_ON_ERROR(ch422g_init(), TAG, "ch422g");
	ESP_RETURN_ON_ERROR(lcd_init(&board->panel), TAG, "lcd");

	if (touch_init(&board->touch) != ESP_OK) {
		ESP_LOGW(TAG, "GT911 not found, running without touch");
		board->touch = NULL;
	}
	return ESP_OK;
}
