#include <stdlib.h>
#include <time.h>
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "board.h"
#include "desk_ota.h"
#include "motion.h"
#include "network.h"
#include "settings.h"
#include "setup_portal.h"
#include "ui.h"

#define BOOT GPIO_NUM_9

static void button(void *unused)
{
    const gpio_config_t input = {
        .pin_bit_mask = BIT64(BOOT), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE
    };
    ESP_ERROR_CHECK(gpio_config(&input));
    unsigned held = 0, challenge = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(30));
        if (desk_update_busy()) {
            if (held >= 24 && lvgl_port_lock(0)) { ui_boot(false); lvgl_port_unlock(); }
            held = challenge = 0;
            continue;
        }
        if (gpio_get_level(BOOT)) {
            if (held && held < 24) desk_update_confirm(challenge);
            if (held >= 24 && lvgl_port_lock(0)) { ui_boot(false); lvgl_port_unlock(); }
            held = 0;
        } else if (++held == 1) {
            challenge = desk_update_challenge();
        } else if (held == 24) {
            if (lvgl_port_lock(0)) { ui_boot(true); lvgl_port_unlock(); }
        } else if (held == 100) {
            // GPIO9 is a strapping pin. Ask for a restart only after release.
            while (!gpio_get_level(BOOT)) vTaskDelay(pdMS_TO_TICKS(50));
            if (desk_update_busy()) continue;
            settings_request_portal();
            esp_restart();
        }
    }
}

void app_main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    esp_log_level_set("wifi", ESP_LOG_NONE);
    ESP_ERROR_CHECK(nvs_flash_init());  // Do not wipe other namespaces on an upgrade.
    static settings_t settings;
    bool settings_ok = settings_read(&settings) != SETTINGS_READ_ERROR;
    bool setup = settings_portal_requested() || !settings.count;
    ESP_ERROR_CHECK(board_init());
    motion_start(board_i2c());
    if (lvgl_port_lock(0)) {
        ui_init();
        lvgl_port_unlock();
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    if (setup) {
        setup_portal_start();
    } else {
        if (xTaskCreate(button, "button", 3072, NULL, 3, NULL) != pdPASS)
            ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
        network_start(&settings);
    }
    desk_update_check_boot(settings_ok);
}
