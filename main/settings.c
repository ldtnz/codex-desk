#include "settings.h"
#include <string.h>

static bool valid_profile(const wifi_profile_t *profile)
{
    if (!profile->ssid[0] || !memchr(profile->ssid, 0, sizeof profile->ssid) ||
        !memchr(profile->password, 0, sizeof profile->password)) return false;
    size_t length = strlen(profile->password);
    if (length == 64)
        return strspn(profile->password, "0123456789abcdefABCDEF") == length;
    return !length || length >= 8;
}

bool settings_valid(const settings_t *settings)
{
    if (!settings || !settings->count || settings->count > WIFI_PROFILE_MAX ||
        (settings->preferred != WIFI_AUTO && settings->preferred >= settings->count))
        return false;
    for (unsigned i = 0; i < settings->count; i++) {
        const wifi_profile_t *profile = &settings->profiles[i];
        if (!valid_profile(profile)) return false;
        for (unsigned j = 0; j < i; j++)
            if (!strcmp(profile->ssid, settings->profiles[j].ssid)) return false;
    }
    return true;
}

#ifndef SETTINGS_VALIDATION_ONLY
#include "nvs.h"

#define SETTINGS_NAMESPACE "codexdesk"
#define SETTINGS_KEY "wifi_v2"
#define LEGACY_KEY "wifi_v1"
#define PORTAL_KEY "portal"

/* Accept both values of the old language flag. Keep the v1 and v2 byte
 * layouts intact across updates and rollback, regardless of UI language. */
typedef struct {
    uint8_t count, preferred, legacy_language;
    wifi_profile_t profiles[WIFI_PROFILE_MAX];
} record_t;
typedef struct {
    wifi_profile_t profile;
    uint8_t legacy_language;
} legacy_record_t;
_Static_assert(sizeof(legacy_record_t) == 99, "Unexpected Wi-Fi v1 layout");
_Static_assert(sizeof(record_t) == 3 + WIFI_PROFILE_MAX * 98, "Unexpected Wi-Fi v2 layout");

static size_t record_size(uint8_t count)
{
    return 3 + count * sizeof(wifi_profile_t);
}

static settings_state_t load_profiles(nvs_handle_t handle, settings_t *settings)
{
    record_t record;
    size_t size = sizeof record;
    esp_err_t status = nvs_get_blob(handle, SETTINGS_KEY, &record, &size);
    if (status == ESP_ERR_NVS_NOT_FOUND) {
        // Accept an existing v1 installation until the first successful v2 save.
        legacy_record_t legacy;
        size = sizeof legacy;
        status = nvs_get_blob(handle, LEGACY_KEY, &legacy, &size);
        if (status == ESP_ERR_NVS_NOT_FOUND) return SETTINGS_EMPTY;
        if (status != ESP_OK || size != sizeof legacy || legacy.legacy_language > 1) return SETTINGS_READ_ERROR;
        settings->profiles[0] = legacy.profile;
        settings->count = 1;
    } else {
        // Never fall back to a replaced password on a read error or a malformed record.
        if (status != ESP_OK || size < 3 || record.count > WIFI_PROFILE_MAX ||
            size != record_size(record.count) || record.legacy_language > 1) return SETTINGS_READ_ERROR;
        settings->count = record.count;
        settings->preferred = record.preferred;
        memcpy(settings->profiles, record.profiles, record.count * sizeof(wifi_profile_t));
    }
    return settings_valid(settings) ? SETTINGS_READY : SETTINGS_READ_ERROR;
}

settings_state_t settings_read(settings_t *settings)
{
    if (!settings) return SETTINGS_READ_ERROR;
    *settings = (settings_t){.preferred = WIFI_AUTO};
    nvs_handle_t handle;
    esp_err_t status = nvs_open(SETTINGS_NAMESPACE, NVS_READONLY, &handle);
    if (status == ESP_ERR_NVS_NOT_FOUND) return SETTINGS_EMPTY;
    if (status != ESP_OK) return SETTINGS_READ_ERROR;
    settings_state_t state = load_profiles(handle, settings);
    nvs_close(handle);
    if (state != SETTINGS_READY) *settings = (settings_t){.preferred = WIFI_AUTO};
    return state;
}

bool settings_load(settings_t *settings) { return settings_read(settings) == SETTINGS_READY; }

bool settings_save(const settings_t *settings)
{
    if (!settings_valid(settings)) return false;
    record_t record = {
        .count = settings->count,
        .preferred = settings->preferred,
        .legacy_language = 1,
    };
    // Omit removed profiles and stale bytes after shortened passwords.
    for (unsigned i = 0; i < settings->count; i++) {
        strcpy(record.profiles[i].ssid, settings->profiles[i].ssid);
        strcpy(record.profiles[i].password, settings->profiles[i].password);
    }
    nvs_handle_t handle;
    if (nvs_open(SETTINGS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return false;
    bool ok = nvs_set_blob(handle, SETTINGS_KEY, &record, record_size(record.count)) == ESP_OK &&
              nvs_commit(handle) == ESP_OK;
    if (ok) {
        // Retire the old key only once the entire replacement is durable.
        esp_err_t erased = nvs_erase_key(handle, LEGACY_KEY);
        ok = erased == ESP_ERR_NVS_NOT_FOUND || (erased == ESP_OK && nvs_commit(handle) == ESP_OK);
    }
    nvs_close(handle);
    return ok;
}

void settings_request_portal(void)
{
    nvs_handle_t handle;
    if (nvs_open(SETTINGS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_u8(handle, PORTAL_KEY, 1) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

bool settings_portal_requested(void)
{
    nvs_handle_t handle;
    if (nvs_open(SETTINGS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) return false;
    uint8_t requested = 0;
    if (nvs_get_u8(handle, PORTAL_KEY, &requested) == ESP_OK &&
        nvs_erase_key(handle, PORTAL_KEY) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
    return requested != 0;
}
#endif
