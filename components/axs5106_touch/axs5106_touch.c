/*
 * Minimal AXS5106 touch driver for the esp_lcd_touch interface.
 * Report layout used here (register 0x01 onward): byte 1 low nibble = point count,
 * bytes 2-3 = X (12 bits, high nibble first), bytes 4-5 = Y (12 bits).
 */
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "axs5106_touch.h"

static const char *TAG = "axs5106";
#define REPORT_REGISTER 0x01
#define REPORT_LENGTH 14

typedef struct {
    esp_lcd_touch_t base;
    i2c_master_dev_handle_t device;
} axs5106_t;

static axs5106_stats_t stats;

void axs5106_touch_stats(axs5106_stats_t *out) { *out = stats; }

static esp_err_t read_report(esp_lcd_touch_handle_t touch)
{
    axs5106_t *self = __containerof(touch, axs5106_t, base);
    uint8_t reg = REPORT_REGISTER, data[REPORT_LENGTH] = {0};
    stats.reads++;
    /* The controller expects the register write and the read as two transactions (a stop between them). */
    esp_err_t status = i2c_master_transmit(self->device, &reg, 1, 50);
    if (status == ESP_OK) status = i2c_master_receive(self->device, data, sizeof(data), 50);
    if (status != ESP_OK) { stats.errors++; stats.last_error = status; return status; }
    uint8_t points = data[1] & 0x0F;
    stats.points = points;
    if (points) { stats.touches++; stats.raw_x = (uint16_t)((data[2] & 0x0F) << 8) | data[3]; stats.raw_y = (uint16_t)((data[4] & 0x0F) << 8) | data[5]; }
    portENTER_CRITICAL(&touch->data.lock);
    touch->data.points = points ? 1 : 0;
    if (points) {
        touch->data.coords[0].x = (uint16_t)((data[2] & 0x0F) << 8) | data[3];
        touch->data.coords[0].y = (uint16_t)((data[4] & 0x0F) << 8) | data[5];
        touch->data.coords[0].strength = 0;
    }
    portEXIT_CRITICAL(&touch->data.lock);
    return ESP_OK;
}

static bool get_xy(esp_lcd_touch_handle_t touch, uint16_t *x, uint16_t *y, uint16_t *strength, uint8_t *count, uint8_t max)
{
    portENTER_CRITICAL(&touch->data.lock);
    *count = touch->data.points > max ? max : touch->data.points;
    for (uint8_t i = 0; i < *count; i++) {
        x[i] = touch->data.coords[i].x;
        y[i] = touch->data.coords[i].y;
        if (strength) strength[i] = touch->data.coords[i].strength;
    }
    touch->data.points = 0;
    portEXIT_CRITICAL(&touch->data.lock);
    return *count > 0;
}

static esp_err_t destroy(esp_lcd_touch_handle_t touch)
{
    axs5106_t *self = __containerof(touch, axs5106_t, base);
    if (self->device) i2c_master_bus_rm_device(self->device);
    free(self);
    return ESP_OK;
}

esp_err_t axs5106_touch_new(i2c_master_bus_handle_t bus, const esp_lcd_touch_config_t *config, esp_lcd_touch_handle_t *out_touch)
{
    ESP_RETURN_ON_FALSE(bus && config && out_touch, ESP_ERR_INVALID_ARG, TAG, "invalid argument");
    axs5106_t *self = calloc(1, sizeof(axs5106_t));
    ESP_RETURN_ON_FALSE(self, ESP_ERR_NO_MEM, TAG, "no memory");
    esp_err_t ret = ESP_OK;
    const i2c_device_config_t device = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = AXS5106_I2C_ADDRESS, .scl_speed_hz = 400000 };
    ESP_GOTO_ON_ERROR(i2c_master_bus_add_device(bus, &device, &self->device), fail, TAG, "add device failed");
    memcpy(&self->base.config, config, sizeof(esp_lcd_touch_config_t));
    self->base.read_data = read_report;
    self->base.get_xy = get_xy;
    self->base.del = destroy;
    portMUX_INITIALIZE(&self->base.data.lock);
    if (config->rst_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t reset = { .mode = GPIO_MODE_OUTPUT, .pin_bit_mask = BIT64(config->rst_gpio_num) };
        ESP_GOTO_ON_ERROR(gpio_config(&reset), fail, TAG, "reset pin failed");
        gpio_set_level(config->rst_gpio_num, 0);
        vTaskDelay(pdMS_TO_TICKS(10));
        gpio_set_level(config->rst_gpio_num, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (config->int_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t interrupt = { .mode = GPIO_MODE_INPUT, .pin_bit_mask = BIT64(config->int_gpio_num) };
        ESP_GOTO_ON_ERROR(gpio_config(&interrupt), fail, TAG, "interrupt pin failed");
    }
    *out_touch = &self->base;
    return ESP_OK;
fail:
    destroy(&self->base);
    return ret;
}
