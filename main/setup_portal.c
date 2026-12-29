#include "setup_portal.h"
#include "settings.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NETWORKS 12
static char networks[MAX_NETWORKS][33];
static int network_count;
static char form_token[33];

/* Treat SSIDs as untrusted text. Option values are local indices, never names. */
static void html_escape(char out[193], const char *ssid)
{
    size_t used = 0;
    for (size_t i = 0; i < 32 && ssid[i]; i++) {
        char c = ssid[i];
        const char *entity = c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" :
                             c == '"' ? "&quot;" : c == '\'' ? "&#39;" : NULL;
        if (entity) {
            size_t length = strlen(entity);
            memcpy(out + used, entity, length);
            used += length;
        } else out[used++] = c;
    }
    out[used] = 0;
}

static int hex_digit(unsigned char c)
{
    if (isdigit(c)) return c - '0';
    if (isxdigit(c)) return tolower(c) - 'a' + 10;
    return -1;
}

/* Decode complete form fields. Reject malformed, truncated and NUL-bearing input. */
static bool field(const char *body, const char *name, char *out, size_t size)
{
    size_t length = strlen(name);
    while (*body) {
        const char *end = strchr(body, '&');
        if (!end) end = body + strlen(body);
        if ((size_t)(end - body) > length && !memcmp(body, name, length) && body[length] == '=') {
            size_t used = 0;
            const char *p = body + length + 1;
            while (p < end) {
                unsigned char c = *p++;
                if (c == '+') c = ' ';
                else if (c == '%') {
                    if (end - p < 2) return false;
                    int high = hex_digit(p[0]), low = hex_digit(p[1]);
                    if (high < 0 || low < 0) return false;
                    c = high * 16 + low;
                    p += 2;
                }
                if (!c || used + 1 >= size) return false;
                out[used++] = (char)c;
            }
            out[used] = 0;
            return true;
        }
        if (!*end) break;
        body = end + 1;
    }
    return false;
}

/* Each row has a stable slot. Only an explicit keep can reuse a saved secret. */
#define MAX_FORM_BYTES 3584
static bool parse_form(const char *body, const settings_t *saved, settings_t *next)
{
    char token[sizeof(form_token)], preference[8];
    if (!field(body, "token", token, sizeof(token)) || !form_token[0] || strcmp(form_token, token) ||
        !field(body, "preferred", preference, sizeof(preference))) return false;
    bool automatic = !strcmp(preference, "auto");
    if (!automatic && (strlen(preference) != 1 || preference[0] < '0' ||
                       preference[0] >= '0' + WIFI_PROFILE_MAX)) return false;

    *next = (settings_t){.preferred = WIFI_AUTO};
    for (unsigned i = 0; i < WIFI_PROFILE_MAX; i++) {
        char key[] = {'n', (char)('0'+i), 0};
        char choice[8];
        if (!field(body, key, choice, sizeof choice)) return false;
        if (!strcmp(choice, "skip") && i >= saved->count) continue;
        if (!strcmp(choice, "drop") && i < saved->count) continue;
        wifi_profile_t *profile = &next->profiles[next->count];
        key[0] = 'p';
        if (!field(body, key, profile->password, sizeof profile->password)) return false;
        if (!strcmp(choice, "keep")) {
            if (i >= saved->count) return false;
            memcpy(profile->ssid, saved->profiles[i].ssid, sizeof profile->ssid);
            if (!profile->password[0]) *profile = saved->profiles[i];
        } else {
            if (!strcmp(choice, "manual")) {
                key[0] = 's';
                if (!field(body, key, profile->ssid, sizeof profile->ssid)) return false;
            } else {
                if (!*choice || strspn(choice,"0123456789") != strlen(choice)) return false;
                unsigned long idx = strtoul(choice, NULL, 10);
                if (idx >= (unsigned long)network_count) return false;
                memcpy(profile->ssid, networks[idx], sizeof profile->ssid);
            }
            if (!profile->password[0]) {
                char open[4];
                key[0] = 'o';
                if (!field(body, key, open, sizeof open) || strcmp(open, "yes")) return false;
            }
        }
        if (!automatic && preference[0] == key[1]) next->preferred = next->count;
        ++next->count;
    }
    return settings_valid(next);
}

#ifdef ESP_PLATFORM
#include "esp_http_server.h"
#include "desk_ota.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ui.h"

void setup_dns_start(esp_netif_t *ap);

static const char styles[] =
    "<meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Codex Desk</title><style>"
    ":root{color-scheme:dark;--accent:#c9fd68;--bg:#101619}*{box-sizing:border-box}"
    "body{margin:0;background:var(--bg);color:#f4f8f6;font:16px/1.45 system-ui,sans-serif}"
    "main{margin:auto;max-width:460px;padding:32px 22px 40px}"
    "header{display:flex;align-items:center;gap:10px;font:700 14px ui-monospace,monospace;"
    "letter-spacing:.1em;color:var(--accent);margin-bottom:28px}"
    "header:before{content:'';width:10px;height:10px;background:var(--accent);border-radius:50%}"
    "h1{font-size:30px;letter-spacing:-.04em;margin:28px 0 6px;line-height:1.15}"
    "p,summary{color:#bac7ca;font-size:15px;margin:6px 0 20px}"
    "summary{cursor:pointer;margin:0}details{margin-top:24px;padding-top:18px;border-top:1px solid #354044}"
    "label{display:block;font-weight:600;margin:18px 0 6px;font-size:14px}"
    "input,select,button{display:block;width:100%;font:inherit;border:1px solid #46565b;"
    "border-radius:12px;padding:12px;background:#1a2226;color:inherit}"
    "input[type=radio]{position:absolute;width:1px;height:1px;opacity:0}"
    "input[type=radio]+label{display:inline-block;margin:0 6px 0 0;padding:10px 18px;"
    "border:1px solid #46565b;border-radius:22px;cursor:pointer}"
    "input:checked+label{background:#243421;color:var(--accent);border-color:var(--accent)}"
    "input:focus-visible+label,input:focus-visible,button:focus-visible,select:focus-visible{outline:2px solid var(--accent);outline-offset:3px}"
    "button{margin:24px 0 0;background:var(--accent);color:var(--bg);border:none;font-weight:700;cursor:pointer}"
    "fieldset{min-width:0;margin:20px 0 0;padding:16px;border:1px solid #354044;border-radius:16px}"
    "legend{padding:0 6px;font-size:14px}fieldset .edit label{margin:12px 0 0}fieldset input{margin-top:5px}"
    "input[type=checkbox]{width:auto;display:inline;margin:0}fieldset p{font-size:13px;margin:6px 0}"
    "button:disabled{opacity:.5}#add{background:#283639;color:white;margin-top:12px}"
    ".ota{color:var(--accent);display:block;text-decoration:none;margin-top:20px;font-weight:600}"
    "[hidden]{display:none}"
    "</style><main><header>CODEX DESK</header>";

static void page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    httpd_resp_sendstr_chunk(req, "<!doctype html><html lang=en>");
    httpd_resp_sendstr_chunk(req, styles);
}

static void network_row(httpd_req_t *req, const settings_t *saved, unsigned i)
{
    const bool stored = i < saved->count;
    char line[384], escaped[193];
    snprintf(line,sizeof line,
        "<fieldset><legend>Network %u</legend>"
        "<select name=n%u aria-label='Wi-Fi %u'>",i+1,i,i+1);
    httpd_resp_sendstr_chunk(req,line);
    if (stored) {
        html_escape(escaped,saved->profiles[i].ssid);
        snprintf(line,sizeof line,"<option value=keep>%s</option>",escaped);
        httpd_resp_sendstr_chunk(req,line);
    } else {
        httpd_resp_sendstr_chunk(req,"<option value=skip>Choose a network</option>");
    }
    for (int j = 0; j < network_count; j++) {
        if (stored && !strcmp(saved->profiles[i].ssid, networks[j])) continue;
        html_escape(escaped,networks[j]);
        snprintf(line,sizeof line,"<option value='%d'>%s</option>",j,escaped);
        httpd_resp_sendstr_chunk(req,line);
    }
    httpd_resp_sendstr_chunk(req,
        "<option value=manual>Enter a network name</option>");
    if (stored) httpd_resp_sendstr_chunk(req,
        "<option value=drop>Remove this network</option>");
    snprintf(line,sizeof line,
        "</select><label class=manual>Network name"
        "<input name=s%u maxlength=32 autocapitalize=none autocorrect=off spellcheck=false></label>"
        "<div class=edit><label>Wi-Fi password<input type=password name=p%u minlength=8 maxlength=64 autocomplete=new-password></label>",i,i);
    httpd_resp_sendstr_chunk(req,line);
    if (stored) httpd_resp_sendstr_chunk(req,
        "<p class=keep>Leave blank to keep the saved password.</p>");
    snprintf(line,sizeof line,
        "<label class=open><input type=checkbox name=o%u value=yes> Open network (no password)</label>"
        "<input type=radio name=preferred value=%u id=r%u%s><label for=r%u>Try first</label></div></fieldset>",
        i,i,i,saved->preferred == i ? " checked" : "",i);
    httpd_resp_sendstr_chunk(req,line);
}

static esp_err_t form(httpd_req_t *req)
{
    settings_t saved;
    settings_load(&saved);
    page(req);
    char line[384];
    snprintf(line, sizeof line,
        "<form action=/save method=post autocomplete=off><input type=hidden name=token value='%s'>",
        form_token);
    httpd_resp_sendstr_chunk(req, line);
    httpd_resp_sendstr_chunk(req,
        "<a class=ota href='http://192.168.4.1/update'>Update firmware →</a><h1>Wi-Fi networks</h1>"
        "<p>Save up to 8 networks on 2.4 GHz. Codex Desk tries the strongest signal first "
        "unless you choose a preferred network.</p>");
    snprintf(line,sizeof line,"<input type=radio name=preferred value=auto id=auto%s>"
        "<label for=auto>Choose automatically</label>",
        saved.preferred == WIFI_AUTO ? " checked" : "");
    httpd_resp_sendstr_chunk(req,line);
    for (unsigned i=0; i<WIFI_PROFILE_MAX; i++) network_row(req,&saved,i);
    httpd_resp_sendstr_chunk(req,
        "<button id=add type=button hidden>+ Add network</button>"
        "<button type=submit>Save and restart</button>"
        "<details><summary>Need help?</summary>"
        "<p>If your network is out of range, choose “Enter a network name”. "
        "To return to setup, hold BOOT for 3 seconds and release.</p>"
        "</details></form></main>"
        "<script>const f=document.forms[0],add=document.getElementById('add'),rows=[...f.querySelectorAll('fieldset')];"
        "function sync(){"
        "let enabled=0;for(const row of rows){const find=s=>row.querySelector(s),n=find('select').value,"
        "use=n!=='drop'&&n!=='skip',keep=n==='keep',ps=find('input[type=password]'),radio=find('input[type=radio]');"
        "enabled+=use;find('.manual').hidden=n!=='manual';find('.manual input').required=n==='manual';"
        "find('.edit').hidden=!use;ps.disabled=!use;if(find('.keep'))find('.keep').hidden=!keep;"
        "if(!use&&radio.checked)document.getElementById('auto').checked=true;radio.disabled=!use;"
        "find('.open').hidden=keep||!!ps.value;ps.required=use&&!keep&&!find('.open input').checked;"
        "if(n!=='skip')row.hidden=false}"
        "add.hidden=!rows.some(r=>r.hidden);f.querySelector('button[type=submit]').disabled=!enabled}"
        "rows.forEach((r,i)=>r.hidden=i>0&&r.querySelector('select').value==='skip');"
        "add.onclick=()=>{const r=rows.find(r=>r.hidden);if(r){r.hidden=false;sync();r.querySelector('select').focus()}};"
        "f.addEventListener('change',sync);f.addEventListener('input',sync);window.addEventListener('pageshow',sync);sync()</script></html>");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t save(httpd_req_t *req)
{
    if (!req->content_len || req->content_len >= MAX_FORM_BYTES)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form. Reload the page and try again.");
    char *body = calloc(1, req->content_len + 1);
    if (!body) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Please try again.");
    size_t received = 0;
    while (received < req->content_len) {
        int count = httpd_req_recv(req, body + received, req->content_len - received);
        if (count <= 0) { free(body); return ESP_FAIL; }
        received += count;
    }
    settings_t next, saved;
    settings_load(&saved);
    bool valid = !memchr(body, 0, received) && parse_form(body, &saved, &next);
    free(body);
    if (!valid) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
        "Check the network names and passwords. Remove duplicates and mark any open networks.");
    if (!settings_save(&next)) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR,
        "Could not save your settings. Try again.");

    page(req);
    httpd_resp_sendstr_chunk(req,
        "<h1>Settings saved</h1><p>Codex Desk will restart. You can reconnect to your usual Wi-Fi.</p></main></html>");
    httpd_resp_sendstr_chunk(req, NULL);
    /* Finish the response before shutting down the access point. */
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return ESP_OK;
}

static esp_err_t redirect(httpd_req_t *req, httpd_err_code_t error)
{
    (void)error;
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "Codex Desk · http://192.168.4.1/");
}

static void scan(void)
{
    wifi_scan_config_t options = { .show_hidden = false };
    if (esp_wifi_scan_start(&options, true) != ESP_OK) return;
    wifi_ap_record_t record;
    while (network_count < MAX_NETWORKS && esp_wifi_scan_get_ap_record(&record) == ESP_OK) {
        if (!record.ssid[0]) continue;
        int i = 0;
        while (i < network_count && strcmp(networks[i], (char *)record.ssid)) i++;
        if (i == network_count) strlcpy(networks[network_count++], (char *)record.ssid, sizeof(networks[0]));
    }
    esp_wifi_clear_ap_list();
}

void setup_portal_start(void)
{
    esp_log_level_set("wifi", ESP_LOG_ERROR);
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    scan();

    /* Generate fresh setup credentials while the radio supplies hardware entropy. */
    static const char alphabet[] = "abcdefghijkmnpqrstuvwxyz23456789";
    char password[13], ssid[16];
    for (size_t i = 0; i < sizeof(password) - 1; i++) password[i] = alphabet[esp_random() % (sizeof(alphabet) - 1)];
    password[sizeof(password) - 1] = 0;
    for (size_t i = 0; i < 4; i++) snprintf(form_token + i * 8, 9, "%08lx", (unsigned long)esp_random());
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP));
    snprintf(ssid, sizeof(ssid), "Desk-%02X%02X", mac[4], mac[5]);
    ESP_ERROR_CHECK(esp_wifi_stop());

    esp_netif_t *ap = esp_netif_create_default_wifi_ap();
    esp_netif_ip_info_t info;
    ESP_ERROR_CHECK(esp_netif_get_ip_info(ap, &info));
    esp_netif_dns_info_t dns = { .ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4.addr = info.ip.addr };
    ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap));
    uint8_t offer_dns = 2;
    ESP_ERROR_CHECK(esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer_dns, sizeof(offer_dns)));
    ESP_ERROR_CHECK(esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns));
    ESP_ERROR_CHECK(esp_netif_dhcps_start(ap));

    wifi_config_t config = { .ap = { .channel = 6, .max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK } };
    strlcpy((char *)config.ap.ssid, ssid, sizeof(config.ap.ssid));
    config.ap.ssid_len = strlen(ssid);
    strlcpy((char *)config.ap.password, password, sizeof(config.ap.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
    setup_dns_start(ap);

    httpd_handle_t server = NULL;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.max_uri_handlers = 5;
    http.max_open_sockets = 3;
    http.lru_purge_enable = true;
    http.stack_size = 10240;
    ESP_ERROR_CHECK(httpd_start(&server, &http));
    const httpd_uri_t routes[] = {
        { .uri = "/", .method = HTTP_GET, .handler = form },
        { .uri = "/save", .method = HTTP_POST, .handler = save },
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) ESP_ERROR_CHECK(httpd_register_uri_handler(server, &routes[i]));
    desk_update_ap(server);
    ESP_ERROR_CHECK(httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, redirect));

    if (lvgl_port_lock(0)) {
        ui_show_setup(ssid, password);
        lvgl_port_unlock();
    }
}
#endif
