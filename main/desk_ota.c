#include "desk_ota.h"
#include "update_policy.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include "esp_app_desc.h"
#include "github_download.h"
#include "ota_stream.h"
#include "driver/gpio.h"
#include "esp_lvgl_port.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "ui.h"

#if !CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT || !CONFIG_SECURE_SIGNED_APPS_RSA_SCHEME || !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "Codex Desk requires signed RSA application updates and rollback"
#endif

#define US_PER_SEC 1000000LL
#define HOST_NAME "codex-desk"
#define PROMPT_SECONDS 30

extern const char update_html[] asm("_binary_ota_html_start");

// The web server owns its tickets. The button, the server and the network
// task share one exclusive update session, including the confirmation phase.
static bool access_point;
static char token[33];
static update_ticket_t ticket;
static int64_t next_prompt;
enum { FREE, BUTTON, WEB_PROMPT, QUEUED, WRITING };
static atomic_int owner;
static release_t offered;
static atomic_uint challenge;
static unsigned sequence;
#define ACCEPTED UINT32_MAX

static bool claim(int mode)
{
    int idle = FREE;
    return atomic_compare_exchange_strong(&owner, &idle, mode);
}

bool desk_update_busy(void)
{
    int state = atomic_load(&owner);
    return state == QUEUED || state == WRITING;
}

bool desk_update_offer(const release_t *release)
{
    if (!lvgl_port_lock(0)) return false;
    bool accepted = atomic_load(&owner) == FREE;
    if (accepted) {
        offered = *release;
        ui_release(offered.version);
    }
    lvgl_port_unlock();
    return accepted;
}

key_mode_t desk_update_press(void)
{
    if (!lvgl_port_lock(0)) return KEY_SPENT;
    key_mode_t mode = KEY_SPENT;
    if (claim(BUTTON)) mode = offered.size ? KEY_INSTALL : KEY_WIFI;
    else if (atomic_load(&owner) == WEB_PROMPT) mode = KEY_APPROVE;
    lvgl_port_unlock();
    return mode;
}

void desk_update_dismiss(void)
{
    if (lvgl_port_lock(0)) {
        ui_boot(BOOT_SCREEN_IDLE);
        lvgl_port_unlock();
    }
    atomic_store(&owner, FREE);
}

unsigned desk_update_challenge(void) { return atomic_load(&challenge); }

void desk_update_confirm(unsigned press)
{
    // A previous press, including a held BOOT at the start of a prompt, cannot accept it.
    if (press && press != ACCEPTED)
        atomic_compare_exchange_strong(&challenge, &press, ACCEPTED);
}

static void show(ota_screen_t state, int percent)
{
    if (lvgl_port_lock(0)) {
        ui_ota(state, percent);
        lvgl_port_unlock();
    }
}

static void prompt(bool visible)
{
    if (lvgl_port_lock(0)) {
        ui_ota_confirm(visible);
        lvgl_port_unlock();
    }
}

static void random_token(char out[33])
{
    for (unsigned i = 0; i < 4; ++i)
        snprintf(out + 8*i, 9, "%08lx", (unsigned long)esp_random());
}

static esp_err_t fail(httpd_req_t *req, const char *status)
{
    // Close even for an early rejection. Do not drain untrusted bodies.
    httpd_resp_set_status(req, status);
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, status);
    return ESP_FAIL;
}

static uint32_t peer_id(httpd_req_t *req)
{
    struct sockaddr_storage storage;
    socklen_t len = sizeof(storage);
    if (getpeername(httpd_req_to_sockfd(req), (struct sockaddr *)&storage, &len)) return 0;
    if (storage.ss_family == AF_INET) return ((struct sockaddr_in *)&storage)->sin_addr.s_addr;
#if CONFIG_LWIP_IPV6
    if (storage.ss_family == AF_INET6) {
        const struct in6_addr *ip = &((struct sockaddr_in6 *)&storage)->sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(ip)) return ip->un.u32_addr[3];
    }
#endif
    return 0;
}

static bool host_allowed(httpd_req_t *req)
{
    char host[64];
    if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof host) != ESP_OK) return false;
    char *port = strchr(host, ':');
    if (port) {
        if (strcmp(port, ":80")) return false;
        *port = 0;
    }
    if (!access_point && (!strcasecmp(host, HOST_NAME ".local") || !strcasecmp(host, HOST_NAME ".local.")))
        return true;
    esp_netif_t *net = esp_netif_get_handle_from_ifkey(access_point ? "WIFI_AP_DEF" : "WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (!net || esp_netif_get_ip_info(net, &info) != ESP_OK || !info.ip.addr) return false;
    char ip[16];
    snprintf(ip, sizeof ip, IPSTR, IP2STR(&info.ip));
    return !strcmp(ip, host);
}

static bool valid_request(httpd_req_t *req)
{
    char submitted[33];
    return host_allowed(req) && token[0] &&
        httpd_req_get_hdr_value_str(req, "X-Desk-Token", submitted, sizeof submitted) == ESP_OK &&
        !strcmp(submitted, token);
}

static esp_err_t page(httpd_req_t *req)
{
    if (!host_allowed(req)) return fail(req, "403 Forbidden");
    char head[384], latest[32] = {0};
    if (!access_point && lvgl_port_lock(100)) {
        strlcpy(latest, ui_latest(), sizeof latest);
        lvgl_port_unlock();
    }
    snprintf(head, sizeof head,
        "<!doctype html><html lang=en><head><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width,initial-scale=1'>"
        "<meta name=desk data-token='%s' data-version='%s' data-ap='%d' data-latest='%s'>",
        token, esp_app_get_description()->version, access_point, latest);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
        "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'");
    if (httpd_resp_sendstr_chunk(req, head) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, update_html) != ESP_OK) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t authorize(httpd_req_t *req)
{
    uint32_t peer = peer_id(req);
    if (!peer || !valid_request(req) || req->content_len) return fail(req, "403 Forbidden");
    int64_t now = esp_timer_get_time();
    if (now < next_prompt || now < ticket.expiry || !claim(WEB_PROMPT)) return fail(req, "409 Conflict");
    if (!access_point) {
        prompt(true);
        if (++sequence == ACCEPTED) sequence = 1;
        atomic_store(&challenge, sequence);
        const int64_t deadline = esp_timer_get_time() + PROMPT_SECONDS * US_PER_SEC;
        while (esp_timer_get_time() < deadline && atomic_load(&challenge) != ACCEPTED)
            vTaskDelay(pdMS_TO_TICKS(40));
        bool granted = atomic_exchange(&challenge, 0) == ACCEPTED;
        prompt(false);
        if (!granted) {
            next_prompt = esp_timer_get_time() + 30 * US_PER_SEC;
            atomic_store(&owner, FREE);
            return fail(req, "408 Request Timeout");
        }
    }
    random_token(ticket.value);
    ticket.peer = peer;
    ticket.expiry = esp_timer_get_time() + 30 * US_PER_SEC;
    atomic_store(&owner, FREE);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, ticket.value);
}

static int web_read(void *context, void *data, size_t length)
{
    return httpd_req_recv(context, data, length);
}

static int remote_read(void *context, void *data, size_t length)
{
    return github_download_read(context, data, length);
}

static void remote_close(void *context) { github_download_close(context); }
static void downloading(int percent) { show(OTA_SCREEN_DOWNLOAD, percent); }
static void receiving(int percent) { show(OTA_SCREEN_RECEIVE, percent); }
static void verifying(void) { show(OTA_SCREEN_VERIFY, 100); }

static void update_failed(void)
{
    show(OTA_SCREEN_ERROR, 0);
    vTaskDelay(pdMS_TO_TICKS(2200));
    show(OTA_SCREEN_IDLE, 0);
    atomic_store(&owner, FREE);
}

void desk_update_install(void)
{
    // Commit the physical action immediately. The feed task takes over as
    // soon as its current request finishes, without a second TLS connection.
    downloading(0);
    atomic_store(&owner, QUEUED);
}

void desk_update_process(void)
{
    int queued = QUEUED;
    if (!atomic_compare_exchange_strong(&owner, &queued, WRITING)) return;
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    if (!slot || slot == esp_ota_get_running_partition() ||
        !update_size(offered.size, slot->size) ||
        !update_newer(offered.version, esp_app_get_description()->version)) {
        update_failed();
        return;
    }
    github_download_t *download = github_download_open(offered.version, offered.size);
    const ota_stream_t stream = {
        .context = download, .read = remote_read, .close = remote_close,
        .version = offered.version, .size = offered.size,
        .progress = downloading, .verify = verifying,
    };
    if (!download || ota_install(&stream, slot)) {
        update_failed();
        return;
    }
    show(OTA_SCREEN_REBOOT, 100);
    vTaskDelay(pdMS_TO_TICKS(1400));
    // GPIO9 is a strapping pin. Only the reboot waits if BOOT is still down.
    while (!gpio_get_level(GPIO_NUM_9)) vTaskDelay(pdMS_TO_TICKS(50));
    esp_restart();
}

static esp_err_t upload(httpd_req_t *req)
{
    char supplied[33], mime[48];
    if (!valid_request(req) ||
        httpd_req_get_hdr_value_str(req, "X-Desk-Ticket", supplied, sizeof supplied) != ESP_OK ||
        !update_redeem(&ticket, supplied, peer_id(req), esp_timer_get_time()))
        return fail(req, "403 Forbidden");
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    if (!slot || slot == esp_ota_get_running_partition() || !update_size(req->content_len, slot->size) ||
        httpd_req_get_hdr_value_str(req, "Content-Type", mime, sizeof mime) != ESP_OK ||
        strcasecmp(mime, "application/octet-stream")) return fail(req, "400 Bad Request");
    if (!claim(WRITING)) return fail(req, "409 Conflict");
    const ota_stream_t stream = {
        .context = req, .read = web_read, .size = req->content_len,
        .progress = receiving, .verify = verifying,
    };
    receiving(0);
    const char *error = ota_install(&stream, slot);
    if (error) {
        fail(req, error);
        update_failed();
        return ESP_FAIL;
    }
    show(OTA_SCREEN_REBOOT, 100);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_sendstr(req, "OK");
    vTaskDelay(pdMS_TO_TICKS(1400));
    esp_restart();
    return ESP_OK;
}

static void add_routes(httpd_handle_t server, bool ap)
{
    access_point = ap;
    random_token(token);
    const httpd_uri_t routes[] = {
        { .uri = "/update", .method = HTTP_GET, .handler = page },
        { .uri = "/authorize", .method = HTTP_POST, .handler = authorize },
        { .uri = "/update", .method = HTTP_POST, .handler = upload },
        { .uri = "/", .method = HTTP_GET, .handler = page },
    };
    for (size_t i = 0; i < (ap ? 3 : 4); ++i)
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
}

void desk_update_ap(httpd_handle_t server)
{
    add_routes(server, true);
}

void desk_update_station(void)
{
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_open_sockets = 3;
    config.stack_size = 10240;
    config.lru_purge_enable = true;
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    add_routes(server, false);
    if (mdns_init() == ESP_OK && mdns_hostname_set(HOST_NAME) == ESP_OK)
        mdns_service_add("Codex Desk", "_http", "_tcp", 80, NULL, 0);
}

static atomic_bool display_responding;
static void display_probe(void *unused)
{
    atomic_store(&display_responding, lv_disp_get_default() && lv_scr_act() &&
                 lv_disp_get_hor_res(NULL) == 320 && lv_disp_get_ver_res(NULL) == 172);
}

void desk_update_check_boot(bool settings_ok)
{
    esp_ota_img_states_t state;
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running || esp_ota_get_state_partition(running, &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) return;
    // Do not require Internet access or a specific network to pass the first boot.
    if (settings_ok && lvgl_port_lock(500)) {
        lv_res_t queued = lv_async_call(display_probe, NULL);
        lvgl_port_unlock();
        if (queued == LV_RES_OK) {
            vTaskDelay(pdMS_TO_TICKS(1500));
            if (atomic_load(&display_responding) && esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) return;
        }
    }
    esp_ota_mark_app_invalid_rollback_and_reboot();
    esp_restart();
}
