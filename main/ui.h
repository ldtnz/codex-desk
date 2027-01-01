#pragma once
#include <stdbool.h>
#include "watch.h"

// All UI calls run under the LVGL port lock.
void ui_init(void);
void ui_show_setup(const char *ssid, const char *password);
void ui_update(const watch_t *watch, link_t link);
typedef enum { BOOT_SCREEN_IDLE, BOOT_SCREEN_WIFI, BOOT_SCREEN_HOLD } boot_screen_t;
void ui_boot(boot_screen_t state);
void ui_release(const char *version);
const char *ui_latest(void);
typedef enum {
    OTA_SCREEN_IDLE, OTA_SCREEN_RECEIVE, OTA_SCREEN_DOWNLOAD, OTA_SCREEN_VERIFY,
    OTA_SCREEN_REBOOT, OTA_SCREEN_ERROR
} ota_screen_t;
void ui_ota(ota_screen_t state, int percent);
void ui_ota_confirm(bool visible);

#ifdef DESK_HOST
bool ui_details_visible(void);
int ui_scroll_offset(void);
#endif
