#pragma once

#include "settings.h"
#include <string.h>

// Keep only the best compatible observation for each saved SSID. The driver
// owns the full scan list and can free it as each result is consumed.
typedef struct {
    bool seen, compatible;
    int8_t rssi;
    uint8_t channel;
} wifi_candidate_t;

typedef enum { AP_OPEN, AP_PERSONAL, AP_UNSUPPORTED } ap_security_t;

static inline bool profile_matches(const wifi_profile_t *p, const char *ssid, ap_security_t security)
{
    return *ssid && !strcmp(p->ssid, ssid) &&
           security == (p->password[0] ? AP_PERSONAL : AP_OPEN);
}

static inline void observe_ap(const settings_t *saved, wifi_candidate_t *list,
                              const char *ssid, ap_security_t security, int8_t rssi, uint8_t channel)
{
    if (!ssid[0]) return;
    for (unsigned i = 0; i < saved->count; i++) {
        const wifi_profile_t *p = &saved->profiles[i];
        if (strcmp(p->ssid, ssid)) continue;
        wifi_candidate_t *ap = &list[i];
        ap->seen = true;
        if (profile_matches(p, ssid, security) && (!ap->compatible || rssi > ap->rssi)) {
            ap->compatible = true;
            ap->rssi = rssi;
            ap->channel = channel;
        }
    }
}

// Prefer the manually selected network if visible, then stronger signals.
// Only unseen profiles may be probed as hidden networks, after visible ones.
static inline uint8_t next_profile(const settings_t *saved, const wifi_candidate_t *list, unsigned tried)
{
    uint8_t best = WIFI_AUTO, hidden = WIFI_AUTO;
    for (uint8_t i = 0; i < saved->count; i++) {
        if (tried & (1u << i)) continue;
        if (!list[i].seen) {
            if (hidden == WIFI_AUTO || i == saved->preferred) hidden = i;
        } else if (list[i].compatible) {
            if (i == saved->preferred) return i;
            if (best == WIFI_AUTO || list[i].rssi > list[best].rssi) best = i;
        }
    }
    return best == WIFI_AUTO ? hidden : best;
}
