#include "github_download.h"
#include "update_policy.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

struct github_download {
    esp_http_client_handle_t client;
    char *location;
    size_t remaining;
    bool invalid;
};

static bool asset_url(const char *url)
{
    static const char prefix[] = "https://release-assets.githubusercontent.com/github-production-release-asset/";
    if (strncmp(url, prefix, sizeof prefix - 1) || !url[sizeof prefix - 1]) return false;
    for (const unsigned char *p = (const unsigned char *)url; *p; ++p)
        if (*p <= ' ' || *p >= 127 || *p == '#' || *p == '\\') return false;
    return true;
}

static esp_err_t on_header(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
    github_download_t *stream = event->user_data;
    const char *key = event->header_key, *value = event->header_value;
    if (!strcasecmp(key, "Location")) {
        // Keep at most one signed URL and never log it. The exact host and
        // scheme must match before the second TLS connection can be opened.
        size_t length = strlen(value);
        if (stream->location || length > 4096 || !asset_url(value)) {
            stream->invalid = true;
        } else {
            stream->location = malloc(length + 1);
            if (stream->location) memcpy(stream->location, value, length + 1);
            else stream->invalid = true;
        }
    } else if (!strcasecmp(key, "Transfer-Encoding") ||
               (!strcasecmp(key, "Content-Encoding") && strcasecmp(value, "identity"))) {
        stream->invalid = true;
    }
    return ESP_OK;
}

void github_download_close(github_download_t *stream)
{
    if (!stream) return;
    if (stream->client) esp_http_client_cleanup(stream->client);
    free(stream->location);
    free(stream);
}

github_download_t *github_download_open(const char *version, size_t expected_size)
{
    uint32_t parts[3];
    if (!version || !update_version(version, parts) || !update_size(expected_size, INT_MAX)) return NULL;
    char source[160];
    int n = snprintf(source, sizeof source,
        "https://github.com/ldtnz/codex-desk/releases/download/v%s/Codex-Desk-%s-OTA.bin",
        version, version);
    if (n < 0 || (size_t)n >= sizeof source) return NULL;
    github_download_t *stream = calloc(1, sizeof *stream);
    if (!stream) return NULL;
    stream->remaining = expected_size;
    for (unsigned hop = 0; hop < 2; ++hop) {
        const char *url = hop ? stream->location : source;
        const esp_http_client_config_t options = {
            .url = url, .user_agent = "CodexDesk (+https://github.com/ldtnz/codex-desk)",
            .crt_bundle_attach = esp_crt_bundle_attach, .disable_auto_redirect = true,
            .timeout_ms = 10000, .buffer_size = 2048,
            // ESP-IDF must fit the whole GET line including GitHub's signed query.
            .buffer_size_tx = (int)strlen(url) + 512,
            .event_handler = on_header, .user_data = stream,
        };
        stream->client = esp_http_client_init(&options);
        esp_http_client_handle_t client = stream->client;
        if (!client || esp_http_client_set_header(client, "Accept", "application/octet-stream") != ESP_OK ||
            esp_http_client_set_header(client, "Accept-Encoding", "identity") != ESP_OK ||
            esp_http_client_set_header(client, "Connection", "close") != ESP_OK ||
            esp_http_client_open(client, 0) != ESP_OK) break;
        int64_t size = esp_http_client_fetch_headers(client);
        if (size < 0 || stream->invalid) break;
        int status = esp_http_client_get_status_code(client);
        if (status == 200 && size == (int64_t)expected_size && (hop || !stream->location) &&
            !esp_http_client_is_chunked_response(client)) return stream;
        if (hop || !stream->location || (status != 302 && status != 307)) break;
        // Never hold two TLS sessions on the ESP32-C6.
        esp_http_client_cleanup(client);
        stream->client = NULL;
    }
    github_download_close(stream);
    return NULL;
}

int github_download_read(github_download_t *stream, void *buffer, size_t length)
{
    if (!stream || !buffer) return -1;
    if (length > stream->remaining) length = stream->remaining;
    if (!length) return 0;
    int n = esp_http_client_read(stream->client, buffer, (int)length);
    if (n <= 0 || (size_t)n > length) return -1;
    stream->remaining -= n;
    if (!stream->remaining && !esp_http_client_is_complete_data_received(stream->client)) return -1;
    return n;
}
