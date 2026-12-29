#include "network.h"

#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_lvgl_port.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "ui.h"
#include "desk_ota.h"
#include "wifi_selection.h"

#define CONNECTED BIT0
#define DISCONNECTED BIT1
#define STARTED BIT2
#define JOIN_MS 15000
#define POLL_SECONDS 65
#define FORECAST_BYTES 32768
#define TIMELINE_BYTES 16384

static EventGroupHandle_t events;
static watch_t watch;
static const settings_t *saved;

static void display(link_t link)
{
    if (lvgl_port_lock(0)) {
        ui_update(&watch, link);
        lvgl_port_unlock();
    }
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        xEventGroupSetBits(events, STARTED);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(events, CONNECTED);
        xEventGroupSetBits(events, DISCONNECTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(events, CONNECTED);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        xEventGroupClearBits(events, CONNECTED);
    }
}

static ap_security_t security(wifi_auth_mode_t mode)
{
    switch (mode) {
        case WIFI_AUTH_OPEN: return AP_OPEN;
        case WIFI_AUTH_WPA2_PSK:
        case WIFI_AUTH_WPA_WPA2_PSK:
        case WIFI_AUTH_WPA3_PSK:
        case WIFI_AUTH_WPA2_WPA3_PSK:
        case WIFI_AUTH_WPA3_EXT_PSK:
        case WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE: return AP_PERSONAL;
        default: return AP_UNSUPPORTED;
    }
}

static void leave_network(void)
{
    if (!(xEventGroupGetBits(events) & DISCONNECTED) && esp_wifi_disconnect() == ESP_OK)
        xEventGroupWaitBits(events, DISCONNECTED, pdFALSE, pdTRUE, pdMS_TO_TICKS(1500));
    xEventGroupClearBits(events, CONNECTED);
}

static bool join(const wifi_profile_t *profile, uint8_t channel)
{
    wifi_config_t station = {0};
    station.sta.threshold.authmode = profile->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    station.sta.channel = channel;
    station.sta.pmf_cfg.capable = true;
    station.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    memcpy(station.sta.ssid, profile->ssid, sizeof(station.sta.ssid));
    memcpy(station.sta.password, profile->password, sizeof(station.sta.password));
    if (esp_wifi_set_config(WIFI_IF_STA, &station) != ESP_OK) return false;
    xEventGroupClearBits(events, CONNECTED | DISCONNECTED);
    if (esp_wifi_connect() != ESP_OK) return false;
    // Both association and DHCP must complete. Bound the wait even if a router
    // accepts the password but never assigns an address.
    EventBits_t bits = xEventGroupWaitBits(events, CONNECTED | DISCONNECTED, pdFALSE, pdFALSE,
                                          pdMS_TO_TICKS(JOIN_MS));
    if (bits & DISCONNECTED) return false;
    wifi_ap_record_t ap;
    if ((bits & CONNECTED) && esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
        profile_matches(profile, (const char *)ap.ssid, security(ap.authmode))) return true;
    leave_network();
    return false;
}

// Only the feed task scans and connects. Callbacks report state changes and
// never reconnect the previous station while a different one is being tried.
static uint8_t join_saved(unsigned tried)
{
    wifi_candidate_t list[WIFI_PROFILE_MAX] = {0};
    if (esp_wifi_scan_start(NULL, true) == ESP_OK) {
        wifi_ap_record_t ap;
        while (esp_wifi_scan_get_ap_record(&ap) == ESP_OK)
            observe_ap(saved, list, (const char *)ap.ssid, security(ap.authmode), ap.rssi, ap.primary);
        esp_wifi_clear_ap_list();
    }
    for (;;) {
        uint8_t index = next_profile(saved, list, tried);
        if (index == WIFI_AUTO || join(&saved->profiles[index], list[index].channel)) return index;
        tried |= 1u << index;
    }
}

typedef struct {
    bool json;
    int64_t expires;
    int64_t retry;
} headers_t;

static int64_t retry_after(const char *text)
{
    char *end;
    long seconds = strtol(text, &end, 10);
    if (end != text && !*end && seconds > 0) return seconds;
    // HTTP dates are in GMT, regardless of the display time zone.
    char month[4], iso[32];
    int d, y, h, m, s;
    if (sscanf(text, "%*3s, %d %3s %d %d:%d:%d GMT", &d, month, &y, &h, &m, &s) == 6) {
        const char *names = "JanFebMarAprMayJunJulAugSepOctNovDec";
        const char *found = strstr(names, month);
        if (found) {
            snprintf(iso, sizeof(iso), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                     y, (int)(found - names) / 3 + 1, d, h, m, s);
            return feed_utc(iso) - time(NULL);
        }
    }
    return 0;
}

static esp_err_t on_header(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
    headers_t *headers = event->user_data;
    const char *key = event->header_key, *value = event->header_value;
    if (!strcasecmp(key, "Content-Type")) headers->json = !strncasecmp(value, "application/json", 16);
    if (!strcasecmp(key, "Retry-After")) headers->retry = retry_after(value);
    if (!strcasecmp(key, "x-published-expires-at")) headers->expires = feed_utc(value);
    return ESP_OK;
}

// Keep the temporary records off the task stack during the TLS handshake.
static bool __attribute__((noinline)) parse_response(bool history, const detail_t *post,
                                                    const char *body, size_t n, int64_t now)
{
    if (post) {
        if (!feed_post(body, n, post->announced, post->id, &watch.cached)) return false;
        watch.cached_at = post->announced;
        watch.cached_extra = post->extra;
        return true;
    }
    if (history) {
        timeline_t next;
        return feed_timeline(body, n, &next) && watch_timeline(&watch, next, now);
    }
    forecast_t next;
    return feed_parse(body, n, &next) && watch_forecast(&watch, next, now);
}

// These two lists include large amounts of history. Stop after the newest
// complete records. A post lookup supplies display text only, never status.
static bool fetch(bool history, const detail_t *post, int64_t *retry, bool *unreachable)
{
    const bool prefix = history || post;
    const int limit = prefix ? TIMELINE_BYTES : FORECAST_BYTES;
    char *body = malloc(limit + 1);
    if (!body) return false;
    headers_t headers = {0};
    const esp_http_client_config_t options = {
        .url = post ? "https://codex-reset.com/api/feed" :
               history ? "https://codex-reset.com/api/timeline" : "https://codex-reset.com/api/forecast",
        .user_agent = "CodexDesk/1.3.1 (+https://github.com/ldtnz/codex-desk)",
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true, .timeout_ms = 10000,
        .event_handler = on_header, .user_data = &headers, .buffer_size = 2048,
    };
    esp_http_client_handle_t client = esp_http_client_init(&options);
    if (!client) { free(body); return false; }
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "Accept-Encoding", "identity");
    esp_http_client_set_header(client, "Connection", "close");
    int n = 0;
    bool complete = false;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0) {
        const int status = esp_http_client_get_status_code(client);
        if (status == 429 || status == 503)
            *retry = headers.retry > POLL_SECONDS ? headers.retry : 180;
        if (status == 200 && headers.json) {
            const int64_t deadline = esp_timer_get_time() + 15000000;
            while (n < limit && esp_timer_get_time() < deadline) {
                int count = esp_http_client_read(client, body + n, limit - n > 2048 ? 2048 : limit - n);
                if (count <= 0) break;
                n += count;
            }
            complete = esp_http_client_is_complete_data_received(client) || (prefix && n == limit);
        }
    } else *unreachable = true;
    esp_http_client_cleanup(client);
    body[n] = 0;
    int64_t now = time(NULL);
    bool ok = n && complete && (!headers.expires || now < headers.expires) &&
              parse_response(history, post, body, n, now);
    free(body);
    return ok;
}

static void read_feeds(void *unused)
{
    bool history = false;
    bool clock_started = false;
    int64_t due = 0;
    int failures = 0;
    int64_t tried[2] = {0}; // High-water mark for each reset kind, even on a miss.
    bool forecast_ok = false, post_slot = false;
    link_t last = LINK_SYNC;
    unsigned offline = 0, transport_errors = 0, clock_waits = 0;
    uint8_t active = WIFI_AUTO;
    xEventGroupWaitBits(events, STARTED, pdFALSE, pdTRUE, portMAX_DELAY);
    for (;;) {
        if (desk_update_busy()) {
            vTaskDelay(pdMS_TO_TICKS(250));
            continue;
        }
        if (active == WIFI_AUTO || !(xEventGroupGetBits(events) & CONNECTED)) {
            display(LINK_WIFI);
            if (active != WIFI_AUTO) leave_network();
            active = join_saved(offline);
            if (active == WIFI_AUTO) {
                offline = 0;
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
            clock_waits = transport_errors = 0;
            if (clock_started && time(NULL) < 1735689600) esp_netif_sntp_start();
            display(last);
        }
        if (!clock_started) {
            esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(3,
                ESP_SNTP_SERVER_LIST("time.cloudflare.com", "time.google.com", "pool.ntp.org"));
            ESP_ERROR_CHECK(esp_netif_sntp_init(&config));
            clock_started = true;
        }
        if (time(NULL) < 1735689600) {
            display(LINK_TIME);
            esp_netif_sntp_sync_wait(pdMS_TO_TICKS(5000));
            if (!desk_update_busy() && time(NULL) < 1735689600 && ++clock_waits >= 6 && saved->count > 1 &&
                (xEventGroupGetBits(events) & CONNECTED)) {
                offline |= 1u << active;
                leave_network();
                active = WIFI_AUTO;
            }
            continue;
        }
        if (esp_timer_get_time() >= due) {
            if (!due) display(LINK_SYNC);
            int64_t retry = 0;
            // Once per new post, and only after two healthy core requests,
            // use one normal poll slot to upgrade a summary. No parallel GETs.
            int64_t now = time(NULL);
            detail_t d = watch_details(&watch, watch_view(&watch, now));
            int64_t next_pair = now + 2 * POLL_SECONDS + 30;
            bool lookup = post_slot && !d.original && d.announced > tried[d.extra] &&
                          watch_fresh(watch.forecast.updated, next_pair) &&
                          watch_fresh(watch.timeline.updated, next_pair);
            if (lookup) tried[d.extra] = d.announced;
            bool unreachable = false;
            bool ok = fetch(history, lookup ? &d : NULL, &retry, &unreachable);
            post_slot = !lookup && history && ok && forecast_ok;
            if (!lookup) {
                if (!history) forecast_ok = ok;
                if (ok) failures = 0;
                else if (failures < 4) failures++;
                last = ok ? LINK_UP : retry ? LINK_LIMIT : LINK_RETRY;
                history = !history;
            }
            int64_t delay = failures > 1 ? POLL_SECONDS << (failures - 1) : POLL_SECONDS;
            if (retry > delay) delay = retry;
            due = esp_timer_get_time() + delay * 1000000LL;
            if (ok || !lookup) display(last);
            // Reuse normal HTTPS attempts as a connectivity signal. HTTP
            // errors and throttling are not reasons to abandon a network.
            if (ok) offline = 0;
            if (!unreachable) transport_errors = 0;
            else if (!desk_update_busy() && !lookup && ++transport_errors >= 2 && saved->count > 1 &&
                     (xEventGroupGetBits(events) & CONNECTED)) {
                offline |= 1u << active;
                leave_network();
                active = WIFI_AUTO;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void network_start(const settings_t *settings)
{
    saved = settings;
    events = xEventGroupCreate();
    if (!events) ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    esp_netif_t *net = esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_netif_set_hostname(net, "codex-desk"));
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
    desk_update_station();
    if (xTaskCreate(read_feeds, "reset_feed", 12288, NULL, 4, NULL) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
}
