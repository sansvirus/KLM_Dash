/*
 * Display board abstraction. One implementation is compiled, picked by Kconfig (KLM_BOARD):
 *
 *   board_waveshare_p4_7b.c  Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510): 7in 1024x600 MIPI-DSI
 *                            (EK79007), GT911 touch, TJA1051 CAN transceiver on board.
 *
 *   board_waveshare_lcd7.c   Waveshare ESP32-S3-Touch-LCD-7 (SKU 27078): 7in 800x480 RGB565,
 *                            GT911 touch, CH422G I/O expander, TJA1051 CAN transceiver on board.
 *   board_guition_5in.c      Guition JC8048W550: 5in 800x480 RGB565, GT911 touch,
 *                            no CAN transceiver: an external 3.3 V one goes on connector P4.
 *
 * Both share the RGB panel and GT911 setup in board_common.c.
 */

#pragma once

#include <stdbool.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "sdkconfig.h"

#if CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B
#define BOARD_LCD_H_RES 1024
#define BOARD_LCD_V_RES 600
#else
#define BOARD_LCD_H_RES 800
#define BOARD_LCD_V_RES 480
#endif

#if CONFIG_KLM_BOARD_WAVESHARE_P4_LCD7B
#define BOARD_NAME "Waveshare ESP32-P4-WIFI6-Touch-LCD-7B"
/* On-board TJA1051, PH2.0 CAN header (Waveshare example 14_twai_transmit). */
#define BOARD_CAN_TX_GPIO 22
#define BOARD_CAN_RX_GPIO 21
#elif CONFIG_KLM_BOARD_WAVESHARE_S3_LCD7
#define BOARD_NAME "Waveshare ESP32-S3-Touch-LCD-7"
/* CAN shares GPIO19/20 with native USB; CH422G EXIO5 high selects CAN. */
#define BOARD_CAN_TX_GPIO 20
#define BOARD_CAN_RX_GPIO 19
#elif CONFIG_KLM_BOARD_GUITION_JC8048W550
#define BOARD_NAME "Guition JC8048W550"
/* Connector P4 (UART1): pin 3 = GPIO17, pin 4 = GPIO18. External 3.3 V transceiver. */
#define BOARD_CAN_TX_GPIO 17
#define BOARD_CAN_RX_GPIO 18
#else
#error "No KLM_BOARD selected"
#endif

typedef struct {
	esp_lcd_panel_handle_t panel;
	esp_lcd_touch_handle_t touch; /* NULL when no touch controller answered */
} board_t;

/* Brings up the backlight, the panel and touch, and routes the CAN pins. */
esp_err_t board_init(board_t* board);

esp_err_t board_set_backlight(bool on);

/* ---- shared helpers, board_common.c ---- */

typedef struct {
	int hsync, vsync, de, pclk;
	int data[16]; /* RGB565: data0-4 = B0-B4, data5-10 = G0-G5, data11-15 = R0-R4 */
	unsigned pclk_hz;
	unsigned hsync_pulse, hsync_back, hsync_front;
	unsigned vsync_pulse, vsync_back, vsync_front;
	bool pclk_active_neg;
} board_rgb_pins_t;

esp_err_t board_common_lcd(const board_rgb_pins_t* pins, esp_lcd_panel_handle_t* out);
esp_err_t board_common_touch(i2c_master_bus_handle_t bus, int int_gpio, esp_lcd_touch_handle_t* out);
esp_err_t board_common_i2c(int sda, int scl, i2c_master_bus_handle_t* out);

#define BOARD_I2C_FREQ_HZ 400000
