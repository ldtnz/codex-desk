#pragma once
#include "driver/i2c_master.h"
#include "esp_err.h"

#define QMI8658_I2C_ADDRESS 0x6B

typedef struct { float ax, ay, az; /* g */ float gx, gy, gz; /* degrees per second */ } qmi8658_sample_t;

/** Configures the accelerometer (±8 g) and gyroscope (±512 dps) at about 250 Hz. */
esp_err_t qmi8658_init(i2c_master_bus_handle_t bus);
/** Reads the latest sample; returns ESP_ERR_NOT_FINISHED when no new data is ready. */
esp_err_t qmi8658_read(qmi8658_sample_t *sample);
