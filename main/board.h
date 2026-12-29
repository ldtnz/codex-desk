#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

/* Waveshare ESP32-C6-Touch-LCD-1.47 pin map, taken from the vendor ESP-IDF board support code. */
#define BOARD_LCD_SCLK 1
#define BOARD_LCD_MOSI 2
#define BOARD_LCD_MISO 3
#define BOARD_LCD_CS 14
#define BOARD_LCD_DC 15
#define BOARD_LCD_RST 22
#define BOARD_LCD_BACKLIGHT 23
#define BOARD_TOUCH_SDA 18
#define BOARD_TOUCH_SCL 19
#define BOARD_TOUCH_RST 20
#define BOARD_TOUCH_INT 21

/* The panel is 172 x 320; the firmware uses it in landscape. */
#define BOARD_WIDTH 320
#define BOARD_HEIGHT 172

/** Initializes the panel, touch controller, backlight, and LVGL port. */
esp_err_t board_init(void);
/** I2C bus shared by the touch controller and the IMU. */
i2c_master_bus_handle_t board_i2c(void);
/** Backlight brightness in percent (0-100). */
void board_set_brightness(uint8_t percent);
