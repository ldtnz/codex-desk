/*
 * Minimal QMI8658 six-axis IMU driver. Register addresses follow the QMI8658 datasheet:
 * WHO_AM_I 0x00 (reads 0x05), CTRL1 0x02, CTRL2 0x03 (accelerometer), CTRL3 0x04 (gyroscope),
 * CTRL7 0x08 (sensor enable), STATUS0 0x2E, AX_L 0x35 (12 bytes of little-endian data), RESET 0x60.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "qmi8658.h"

static const char *TAG = "qmi8658";
static i2c_master_dev_handle_t device;

#define REG_WHO_AM_I 0x00
#define REG_CTRL1 0x02
#define REG_CTRL2 0x03
#define REG_CTRL3 0x04
#define REG_CTRL7 0x08
#define REG_STATUS0 0x2E
#define REG_AX_L 0x35
#define REG_RESET 0x60
#define ACCEL_LSB_PER_G 4096.0f   /* ±8 g */
#define GYRO_LSB_PER_DPS 64.0f    /* ±512 dps */

static esp_err_t write_register(uint8_t reg, uint8_t value)
{
    const uint8_t data[2] = { reg, value };
    return i2c_master_transmit(device, data, sizeof(data), 50);
}

static esp_err_t read_registers(uint8_t reg, uint8_t *data, size_t length)
{
    return i2c_master_transmit_receive(device, &reg, 1, data, length, 50);
}

esp_err_t qmi8658_init(i2c_master_bus_handle_t bus)
{
    const i2c_device_config_t config = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = QMI8658_I2C_ADDRESS, .scl_speed_hz = 400000 };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &config, &device), TAG, "add device");
    uint8_t id = 0;
    ESP_RETURN_ON_ERROR(read_registers(REG_WHO_AM_I, &id, 1), TAG, "identify");
    ESP_RETURN_ON_FALSE(id == 0x05, ESP_ERR_NOT_FOUND, TAG, "unexpected id 0x%02x", id);
    ESP_RETURN_ON_ERROR(write_register(REG_RESET, 0xB0), TAG, "reset");
    vTaskDelay(pdMS_TO_TICKS(15));
    ESP_RETURN_ON_ERROR(write_register(REG_CTRL1, 0x40), TAG, "auto increment");
    ESP_RETURN_ON_ERROR(write_register(REG_CTRL2, 0x25), TAG, "accelerometer");  /* ±8 g, ~250 Hz */
    ESP_RETURN_ON_ERROR(write_register(REG_CTRL3, 0x55), TAG, "gyroscope");      /* ±512 dps, ~250 Hz */
    ESP_RETURN_ON_ERROR(write_register(REG_CTRL7, 0x03), TAG, "enable");
    return ESP_OK;
}

esp_err_t qmi8658_read(qmi8658_sample_t *sample)
{
    uint8_t status = 0, raw[12];
    ESP_RETURN_ON_ERROR(read_registers(REG_STATUS0, &status, 1), TAG, "status");
    if (!(status & 0x03)) return ESP_ERR_NOT_FINISHED;
    ESP_RETURN_ON_ERROR(read_registers(REG_AX_L, raw, sizeof(raw)), TAG, "data");
    int16_t v[6];
    for (int i = 0; i < 6; i++) v[i] = (int16_t)(raw[2 * i] | (raw[2 * i + 1] << 8));
    sample->ax = v[0] / ACCEL_LSB_PER_G; sample->ay = v[1] / ACCEL_LSB_PER_G; sample->az = v[2] / ACCEL_LSB_PER_G;
    sample->gx = v[3] / GYRO_LSB_PER_DPS; sample->gy = v[4] / GYRO_LSB_PER_DPS; sample->gz = v[5] / GYRO_LSB_PER_DPS;
    return ESP_OK;
}
