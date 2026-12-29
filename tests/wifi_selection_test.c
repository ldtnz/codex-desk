#include "wifi_selection.h"
#include <assert.h>
#include <stdio.h>

static void ordering(void)
{
    settings_t s = {
        .count = 4, .preferred = WIFI_AUTO,
        .profiles = {{"One", "test-one"}, {"Two", "test-two"}, {"Three", ""}, {"Hidden", "test-hidden"}}
    };
    wifi_candidate_t list[WIFI_PROFILE_MAX] = {0};
    observe_ap(&s, list, "One", AP_PERSONAL, -86, 1);
    observe_ap(&s, list, "Two", AP_PERSONAL, -50, 2);
    observe_ap(&s, list, "Three", AP_OPEN, -70, 3);
    observe_ap(&s, list, "One", AP_PERSONAL, -42, 4);
    observe_ap(&s, list, "One", AP_PERSONAL, -55, 5);
    observe_ap(&s, list, "One", AP_OPEN, -12, 6);
    assert(list[0].rssi == -42 && list[0].channel == 4);
    assert(next_profile(&s, list, 0) == 0);
    assert(next_profile(&s, list, 1) == 1);
    assert(next_profile(&s, list, 3) == 2);
    assert(next_profile(&s, list, 7) == 3);
    assert(next_profile(&s, list, 15) == WIFI_AUTO);
    s.preferred = 2;
    assert(next_profile(&s, list, 0) == 2);
    assert(next_profile(&s, list, 4) == 0);
    s.preferred = 3;
    assert(next_profile(&s, list, 0) == 0); // Invisible preference cannot stall a visible network.
    memset(list, 0, sizeof list);
    assert(next_profile(&s, list, 0) == 3);
    assert(next_profile(&s, list, 8) == 0);
}

static void security_modes(void)
{
    settings_t s = {
        .count = 3, .preferred = 0,
        .profiles = {{"One", "test-one"}, {"Two", "test-two"}, {"Guest", ""}}
    };
    wifi_candidate_t list[WIFI_PROFILE_MAX] = {0};
    observe_ap(&s, list, "One-Guest", AP_PERSONAL, -10, 1);
    observe_ap(&s, list, "TWO", AP_PERSONAL, -10, 1);
    observe_ap(&s, list, "", AP_OPEN, -10, 1);
    observe_ap(&s, list, "Unknown", AP_OPEN, -10, 1);
    assert(!list[0].seen && !list[1].seen && !list[2].seen);
    observe_ap(&s, list, "One", AP_OPEN, -20, 1);
    observe_ap(&s, list, "Two", AP_UNSUPPORTED, -30, 2);
    observe_ap(&s, list, "Guest", AP_PERSONAL, -40, 3);
    assert(next_profile(&s, list, 0) == WIFI_AUTO);
    observe_ap(&s, list, "Two", AP_PERSONAL, -85, 7);
    assert(next_profile(&s, list, 0) == 1);
    assert(!profile_matches(&s.profiles[0], "One", AP_OPEN));
    assert(!profile_matches(&s.profiles[0], "one", AP_PERSONAL));
    assert(!profile_matches(&s.profiles[2], "Guest", AP_UNSUPPORTED));
    assert(profile_matches(&s.profiles[2], "Guest", AP_OPEN));
}

static void bounds(void)
{
    settings_t s = { .preferred = WIFI_AUTO };
    wifi_candidate_t list[WIFI_PROFILE_MAX] = {0};
    assert(next_profile(&s, list, 0) == WIFI_AUTO);
    s.count = WIFI_PROFILE_MAX;
    for (unsigned i = 0; i < s.count; ++i) {
        memset(s.profiles[i].ssid, 'A' + i, 32);
        observe_ap(&s, list, s.profiles[i].ssid, AP_OPEN, -67, 1);
    }
    unsigned skip = 0;
    for (unsigned i = 0; i < s.count; i++) {
        assert(next_profile(&s, list, skip) == i);
        skip |= 1u << i;
    }
    assert(next_profile(&s, list, skip) == WIFI_AUTO);
}

int main(void)
{
    ordering();
    security_modes();
    bounds();
    puts("Wi-Fi selection OK");
}
