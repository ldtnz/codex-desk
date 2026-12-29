#include "motion.h"
#include "orientation.h"
#include "qmi8658.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "nvs.h"

static const char *TAG = "motion";
#define NAMESPACE "desk_motion"
// The older orient_v2 key encoded a manual axis correction, not a rotation lock.
#define MODE_KEY "rotation_lock"

// The LVGL lock protects all orientation state and the corresponding panel change.
static orientation_t state = {
#if CONFIG_DESK_ROTATION_270
    .native_270 = true
#else
    .native_270 = false
#endif
};

static void apply(void)
{
    lv_disp_set_rotation(lv_disp_get_default(), state.flipped ? LV_DISP_ROT_180 : LV_DISP_ROT_NONE);
}

void motion_touch(bool down)
{
    orientation_touch(&state, down);
}

bool motion_is_locked(void)
{
    return state.locked;
}

bool motion_toggle_lock(void)
{
    uint8_t mode = orientation_next_mode(&state);
    nvs_handle_t handle;
    if (nvs_open(NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return false;
    bool saved = nvs_set_u8(handle, MODE_KEY, mode) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    if (saved) orientation_set_mode(&state, mode);
    return saved;
}

static void run(void *argument)
{
    (void)argument;
    for (;;) {
        qmi8658_sample_t sample;
        if (qmi8658_read(&sample) == ESP_OK && lvgl_port_lock(25)) {
            uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
            if (orientation_sample(&state, sample.ax, now_ms)) apply();
            lvgl_port_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void motion_start(i2c_master_bus_handle_t bus)
{
    uint8_t mode = ORIENT_AUTO;
    nvs_handle_t handle;
    if (nvs_open(NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        if (nvs_get_u8(handle, MODE_KEY, &mode) != ESP_OK) mode = ORIENT_AUTO;
        nvs_close(handle);
    }
    if (lvgl_port_lock(0)) {
        orientation_set_mode(&state, mode);
        if (state.flipped) apply();
        lvgl_port_unlock();
    }

    esp_err_t status = qmi8658_init(bus);
    if (status != ESP_OK) {
        ESP_LOGW(TAG, "IMU unavailable (%s); orientation stays fixed.", esp_err_to_name(status));
        return;
    }
    if (xTaskCreate(run, "motion", 3072, NULL, 3, NULL) != pdPASS)
        ESP_LOGW(TAG, "Could not start orientation sensing.");
}
