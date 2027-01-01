idf_component_register(
    SRCS "main.c" "board.c" "motion.c" "feed.c" "watch.c" "ui.c" "network.c"
         "setup_portal.c" "setup_dns.c" "settings.c" "desk_ota.c" "ota_stream.c"
         "github_download.c" "fonts/desk_mono_11.c"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "ota.html"
    REQUIRES nvs_flash esp_partition esp_timer esp_driver_spi esp_driver_i2c esp_driver_ledc
             esp_driver_gpio esp_lcd esp_lcd_jd9853 axs5106_touch qmi8658 esp_wifi
             esp_netif esp_event esp_http_client esp_http_server mbedtls json
             app_update esp_app_format bootloader_support mdns)
