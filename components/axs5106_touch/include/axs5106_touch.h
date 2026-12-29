#pragma once
#include "driver/i2c_master.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 7-bit I2C address of the AXS5106 capacitive touch controller. */
#define AXS5106_I2C_ADDRESS 0x63

/**
 * Creates an esp_lcd_touch driver for the AXS5106 on an existing I2C master bus.
 * The controller reports up to two points; this driver exposes the first one.
 */
/** Diagnostic counters for bring-up. */
typedef struct { uint32_t reads, errors, touches; esp_err_t last_error; uint8_t points; uint16_t raw_x, raw_y; } axs5106_stats_t;
void axs5106_touch_stats(axs5106_stats_t *out);

esp_err_t axs5106_touch_new(i2c_master_bus_handle_t bus, const esp_lcd_touch_config_t *config, esp_lcd_touch_handle_t *out_touch);

#ifdef __cplusplus
}
#endif
