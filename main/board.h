/*
 * Waveshare ESP32-S3-Touch-LCD-7 (SKU 27078), 800x480 RGB565 panel, GT911 touch,
 * CH422G I/O expander, TJA1051 CAN transceiver.
 *
 * Pin map from https://docs.waveshare.com/ESP32-S3-Touch-LCD-7 (retrieved 2026-12-01).
 * Panel timings from the NuttX board page for the same board (16 MHz, 4/8/8, 4/8/8).
 */

#pragma once

#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"

#define BOARD_LCD_H_RES 800
#define BOARD_LCD_V_RES 480

/* CAN shares GPIO19/20 with native USB; CH422G EXIO5 high selects CAN. */
#define BOARD_CAN_TX_GPIO 20
#define BOARD_CAN_RX_GPIO 19

typedef struct {
	esp_lcd_panel_handle_t panel;
	esp_lcd_touch_handle_t touch; /* NULL when no touch controller answered */
} board_t;

/* Brings up I2C, the CH422G (backlight on, touch reset, CAN selected), the RGB panel and touch. */
esp_err_t board_init(board_t* board);

/* Backlight on/off through CH422G EXIO2. */
esp_err_t board_set_backlight(bool on);
