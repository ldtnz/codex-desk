#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { BOOT_UPDATE_HINT_MS = 500, BOOT_UPDATE_MS = 2000, BOOT_WIFI_MS = 3000 };

// Latch one purpose on the falling edge. In particular, a failed or completed
// install must not turn a still-held button into a request for Wi-Fi setup.
typedef enum { KEY_UP, KEY_INSTALL, KEY_WIFI, KEY_APPROVE, KEY_SPENT } key_mode_t;
typedef enum {
    KEY_NONE, KEY_HINT_INSTALL, KEY_HINT_WIFI, KEY_START_INSTALL,
    KEY_START_WIFI, KEY_DISMISS, KEY_CONFIRM
} key_action_t;

typedef struct {
    key_mode_t mode;
    int64_t start_ms;
    bool hinted;
} boot_key_t;

static inline key_action_t boot_sample(boot_key_t *key, bool down, int64_t now_ms)
{
    int64_t elapsed = now_ms - key->start_ms;
    key_mode_t mode = key->mode;
    if (!down) key->mode = KEY_UP;
    if (mode == KEY_UP || mode == KEY_SPENT) return KEY_NONE;
    if (mode == KEY_APPROVE)
        return !down && elapsed < 700 ? KEY_CONFIRM : KEY_NONE;
    if (mode == KEY_INSTALL && elapsed >= BOOT_UPDATE_MS) {
        if (down) key->mode = KEY_SPENT;
        return KEY_START_INSTALL;
    }
    if (!down) return mode == KEY_WIFI && elapsed >= BOOT_WIFI_MS ? KEY_START_WIFI : KEY_DISMISS;
    if (!key->hinted && elapsed >= BOOT_UPDATE_HINT_MS) {
        key->hinted = true;
        return mode == KEY_INSTALL ? KEY_HINT_INSTALL : KEY_HINT_WIFI;
    }
    return KEY_NONE;
}
