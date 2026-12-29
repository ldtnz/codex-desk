#pragma once
#include <stdbool.h>
#include <stdint.h>

#define WIFI_PROFILE_MAX 8
#define WIFI_AUTO 255

typedef struct {
    char ssid[33];
    char password[65];
} wifi_profile_t;

typedef struct {
    wifi_profile_t profiles[WIFI_PROFILE_MAX];
    uint8_t count;
    uint8_t preferred; // Zero-based profile index, or WIFI_AUTO for signal-based selection.
} settings_t;

bool settings_valid(const settings_t *settings);
typedef enum { SETTINGS_READ_ERROR, SETTINGS_EMPTY, SETTINGS_READY } settings_state_t;
settings_state_t settings_read(settings_t *settings);
bool settings_load(settings_t *settings);
bool settings_save(const settings_t *settings);
/* Consumes a single request to open the setup portal on this boot. */
bool settings_portal_requested(void);
void settings_request_portal(void);
