#include "settings.h"
#include "nvs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// A staged blob models power loss before commit. No device or network needed.
typedef struct {
    uint8_t bytes[1024];
    size_t size;
} blob_t;
static blob_t legacy, saved, staged;
static bool fail_commit, fail_open, fail_read;
static uint8_t portal;

esp_err_t nvs_open(const char *name, nvs_open_mode_t mode, nvs_handle_t *handle)
{
    assert(!strcmp(name, "codexdesk"));
    *handle = mode;
    return fail_open ? ESP_FAIL : ESP_OK;
}

void nvs_close(nvs_handle_t handle)
{
    (void)handle;
    staged.size = 0;
}

esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *value, size_t *size)
{
    assert(handle == NVS_READONLY);
    assert(!strcmp(key, "wifi_v1") || !strcmp(key, "wifi_v2"));
    const blob_t *blob = !strcmp(key, "wifi_v1") ? &legacy : &saved;
    if (blob == &saved && fail_read) return ESP_FAIL;
    if (!blob->size) return ESP_ERR_NVS_NOT_FOUND;
    if (blob->size > *size) return ESP_ERR_NVS_INVALID_LENGTH;
    *size = blob->size;
    memcpy(value, blob->bytes, *size);
    return ESP_OK;
}

esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *value, size_t size)
{
    assert(handle == NVS_READWRITE && !strcmp(key, "wifi_v2"));
    assert(size <= sizeof staged.bytes);
    memcpy(staged.bytes, value, size);
    staged.size = size;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t handle)
{
    assert(handle == NVS_READWRITE);
    if (fail_commit) return ESP_FAIL;
    if (staged.size) saved = staged;
    staged.size = 0;
    return ESP_OK;
}

esp_err_t nvs_set_u8(nvs_handle_t handle, const char *key, uint8_t value)
{
    assert(handle == NVS_READWRITE && !strcmp(key, "portal"));
    portal = value;
    return ESP_OK;
}

esp_err_t nvs_get_u8(nvs_handle_t handle, const char *key, uint8_t *value)
{
    assert(handle == NVS_READWRITE && !strcmp(key, "portal"));
    *value = portal;
    return portal ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}

esp_err_t nvs_erase_key(nvs_handle_t handle, const char *key)
{
    assert(handle == NVS_READWRITE);
    if (!strcmp(key, "portal")) {
        portal = 0;
        return ESP_OK;
    }
    assert(!strcmp(key, "wifi_v1") && saved.size && !staged.size);
    if (!legacy.size) return ESP_ERR_NVS_NOT_FOUND;
    legacy.size = 0;
    return ESP_OK;
}

static void expect_empty(void)
{
    settings_t s;
    memset(&s, 0x7f, sizeof s);
    assert(!settings_load(&s));
    assert(!s.count && s.preferred == WIFI_AUTO);
    for (unsigned i = 0; i < WIFI_PROFILE_MAX; i++)
        assert(!s.profiles[i].ssid[0] && !s.profiles[i].password[0]);
}

static void validation(void)
{
    settings_t s = {.preferred = WIFI_AUTO};
    assert(!settings_valid(NULL) && !settings_valid(&s));
    s.count = 1;
    assert(!settings_valid(&s));
    wifi_profile_t *p = s.profiles;
    memset(p->ssid, 'A', sizeof p->ssid);
    assert(!settings_valid(&s));
    p->ssid[32] = 0;
    assert(settings_valid(&s));
    strcpy(p->password, "1234567");
    assert(!settings_valid(&s));
    strcpy(p->password, "12345678");
    assert(settings_valid(&s));
    memset(p->password, 'A', sizeof p->password);
    assert(!settings_valid(&s));
    p->password[64] = 0;
    assert(settings_valid(&s));
    p->password[0] = 'z';
    assert(!settings_valid(&s));
    p->password[63] = 0;
    assert(settings_valid(&s));
    s.preferred = 1;
    assert(!settings_valid(&s));
    s.count = 2;
    s.profiles[1] = *p;
    assert(!settings_valid(&s));
    s.profiles[1].ssid[0] = 'a';
    assert(settings_valid(&s));
    s.count = WIFI_PROFILE_MAX + 1;
    assert(!settings_save(&s));
}

int main(void)
{
    validation();
    expect_empty();
    settings_t s;
    assert(settings_read(&s) == SETTINGS_EMPTY);
    legacy.size = 99;
    memcpy(legacy.bytes, "legacy-test", 11);
    memcpy(legacy.bytes + 33, "xxxxxxxx", 8);
    legacy.bytes[98] = 1;
    assert(settings_load(&s));
    assert(s.count == 1 && s.preferred == WIFI_AUTO);
    assert(!strcmp(s.profiles[0].ssid, "legacy-test"));
    assert(!strcmp(s.profiles[0].password, "xxxxxxxx"));
    fail_read = true;
    assert(settings_read(&s) == SETTINGS_READ_ERROR);
    expect_empty();
    fail_read = false;
    fail_commit = true;
    assert(!settings_save(&s));
    assert(legacy.size && !saved.size && settings_load(&s));
    fail_commit = false;
    for (unsigned i = 1; i < WIFI_PROFILE_MAX; i++)
        snprintf(s.profiles[i].ssid, sizeof s.profiles[i].ssid, "example-%u", i);
    s.count = WIFI_PROFILE_MAX;
    s.preferred = 5;
    settings_request_portal();
    assert(settings_save(&s));
    assert(!legacy.size && settings_portal_requested() && !settings_portal_requested());
    settings_t restored;
    assert(settings_load(&restored));
    assert(restored.preferred == 5 && restored.count == WIFI_PROFILE_MAX);
    assert(!memcmp(s.profiles, restored.profiles, sizeof s.profiles));
    // A previous release may have saved either language. An update reads
    // all eight profiles without rewriting any of the on-device settings.
    assert(saved.bytes[2] == 1);
    saved.bytes[2] = 0;
    assert(settings_read(&restored) == SETTINGS_READY && restored.preferred == 5);
    assert(restored.count == WIFI_PROFILE_MAX && saved.bytes[2] == 0);
    assert(!memcmp(s.profiles, restored.profiles, sizeof s.profiles));

    s.count = 1;
    s.preferred = WIFI_AUTO;
    s.profiles[0].password[0] = 0;
    fail_commit = true;
    assert(!settings_save(&s));
    assert(settings_load(&restored) && restored.count == WIFI_PROFILE_MAX);
    fail_commit = false;
    assert(settings_save(&s) && saved.size == 3 + sizeof(wifi_profile_t));
    assert(settings_load(&restored) && restored.count == 1);
    for (unsigned i = 0; i < sizeof restored.profiles[0].password; i++)
        assert(!restored.profiles[0].password[i]);
    assert(!restored.profiles[1].ssid[0]);
    // A damaged record must never reactivate obsolete credentials.
    legacy.size = 99;
    fail_open = true;
    expect_empty();
    fail_open = false;
    saved.bytes[2] = 2;
    expect_empty();
    saved.bytes[2] = 0;
    saved.size--;
    expect_empty();
    saved.size = 1;
    expect_empty();
    saved.size = sizeof saved.bytes;
    expect_empty();
    saved.size = 0;
    legacy.bytes[98] = 9;
    expect_empty();
    puts("settings OK");
}
