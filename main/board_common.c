#include "board.h"

#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"

static const char* TAG = "board";

esp_err_t board_common_i2c(int sda, int scl, i2c_master_bus_handle_t* out) {
	i2c_master_bus_config_t bus_cfg = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = sda,
		.scl_io_num = scl,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
		.flags.enable_internal_pullup = true,
	};
	return i2c_new_master_bus(&bus_cfg, out);
}

esp_err_t board_common_lcd(const board_rgb_pins_t* p, esp_lcd_panel_handle_t* out) {
	esp_lcd_rgb_panel_config_t cfg = {
		.clk_src = LCD_CLK_SRC_DEFAULT,
		.timings = {
			.pclk_hz = p->pclk_hz,
			.h_res = BOARD_LCD_H_RES,
			.v_res = BOARD_LCD_V_RES,
			.hsync_pulse_width = p->hsync_pulse,
			.hsync_back_porch = p->hsync_back,
			.hsync_front_porch = p->hsync_front,
			.vsync_pulse_width = p->vsync_pulse,
			.vsync_back_porch = p->vsync_back,
			.vsync_front_porch = p->vsync_front,
			.flags.pclk_active_neg = p->pclk_active_neg,
		},
		.data_width = 16,
		.bits_per_pixel = 16,
		.num_fbs = 2,
		.bounce_buffer_size_px = BOARD_LCD_H_RES * 10,
		.hsync_gpio_num = p->hsync,
		.vsync_gpio_num = p->vsync,
		.de_gpio_num = p->de,
		.pclk_gpio_num = p->pclk,
		.disp_gpio_num = -1,
		.flags.fb_in_psram = 1,
	};
	for (int i = 0; i < 16; i++) {
		cfg.data_gpio_nums[i] = p->data[i];
	}

	ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&cfg, out), TAG, "rgb panel");
	ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(*out), TAG, "panel reset");
	ESP_RETURN_ON_ERROR(esp_lcd_panel_init(*out), TAG, "panel init");
	return ESP_OK;
}

esp_err_t board_common_touch(i2c_master_bus_handle_t bus, int int_gpio, esp_lcd_touch_handle_t* out) {
	esp_lcd_panel_io_handle_t io = NULL;
	esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
	io_cfg.scl_speed_hz = BOARD_I2C_FREQ_HZ;
	ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(bus, &io_cfg, &io), TAG, "touch io");

	esp_lcd_touch_config_t tp_cfg = {
		.x_max = BOARD_LCD_H_RES,
		.y_max = BOARD_LCD_V_RES,
		.rst_gpio_num = GPIO_NUM_NC,
		.int_gpio_num = int_gpio,
	};
	return esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, out);
}
