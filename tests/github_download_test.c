#include "github_download.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define ASSET "https://release-assets.githubusercontent.com/github-production-release-asset/1/asset"
#define SIZE 8192

struct esp_http_client {
    esp_http_client_config_t options;
    unsigned headers;
    int status, size;
    const char *location, *encoding;
    bool duplicate, chunked, incomplete;
    int delivered;
};

static struct esp_http_client replies[2];
static unsigned opened, closed;

static void reset(void)
{
    assert(opened == closed);
    opened = closed = 0;
    replies[0] = (struct esp_http_client){.status=302, .location=ASSET};
    replies[1] = (struct esp_http_client){.status=200, .size=SIZE};
}

esp_err_t esp_crt_bundle_attach(void *conf) { (void)conf; return ESP_OK; }

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *opts)
{
    assert(opened == closed && opened < 2);
    assert(opts->crt_bundle_attach == esp_crt_bundle_attach && opts->disable_auto_redirect);
    assert(opts->timeout_ms > 0 && opts->timeout_ms <= 10000);
    assert(opts->buffer_size_tx > (int)strlen(opts->url) + 128);
    assert(!strcmp(opts->url, opened ? replies[0].location :
        "https://github.com/ldtnz/codex-desk/releases/download/v1.10.0/Codex-Desk-1.10.0-OTA.bin"));
    replies[opened].options = *opts;
    return &replies[opened++];
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t c)
{
    assert(c == &replies[closed++]);
    return ESP_OK;
}

esp_err_t esp_http_client_set_header(esp_http_client_handle_t c, const char *key, const char *value)
{
    if (!strcmp(key, "Accept") && !strcmp(value, "application/octet-stream")) c->headers |= 1;
    if (!strcmp(key, "Accept-Encoding") && !strcmp(value, "identity")) c->headers |= 2;
    if (!strcmp(key, "Connection") && !strcmp(value, "close")) c->headers |= 4;
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t c, int length)
{
    assert(!length && c->headers == 7);
    return ESP_OK;
}

static void header(esp_http_client_handle_t c, const char *name, const char *value)
{
    esp_http_client_event_t event = {HTTP_EVENT_ON_HEADER, c->options.user_data, name, value};
    c->options.event_handler(&event);
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    if (c->location) header(c, "location", c->location);
    if (c->duplicate) header(c, "Location", ASSET);
    if (c->encoding) header(c, "Content-Encoding", c->encoding);
    return c->size;
}

int esp_http_client_get_status_code(esp_http_client_handle_t c) { return c->status; }
bool esp_http_client_is_chunked_response(esp_http_client_handle_t c) { return c->chunked; }
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t c) { return !c->incomplete; }
int esp_http_client_read(esp_http_client_handle_t c, char *buffer, int length)
{
    if (length > 1500) length = 1500;
    c->delivered += length;
    assert(c->delivered <= SIZE);
    memset(buffer, 42, length);
    return length;
}

int main(void)
{
    reset();
    assert(!github_download_open("1.2.3/other", SIZE));
    assert(!github_download_open("1.10.0", SIZE - 1));
    assert(!opened);
    char url[4300] = ASSET "?q=";
    memset(url+strlen(url), 'x', sizeof url - strlen(url) - 1);
    const char *bad[] = {
        NULL, url, ASSET "#fragment", ASSET "\r\nX-Header: test", ASSET "\\bait",
        "http://release-assets.githubusercontent.com/github-production-release-asset/1/asset",
        "https://release-assets.githubusercontent.com.example.org/github-production-release-asset/1/asset",
        "https://release-assets.githubusercontent.com@evil.example/github-production-release-asset/1/asset",
        "https://example.org/firmware", "/relative/path"
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        reset();
        replies[0].location = bad[i];
        assert(!github_download_open("1.10.0", SIZE) && opened == 1);
    }
    reset();
    replies[0].duplicate = true;
    assert(!github_download_open("1.10.0", SIZE) && opened == 1);
    for (int i = 0; i < 6; ++i) {
        reset();
        if (i == 0) replies[1].size = SIZE + 1;
        if (i == 1) replies[1].size = 0;
        if (i == 2) replies[1].status = 206;
        if (i == 3) replies[1].encoding = "gzip";
        if (i == 4) replies[1].chunked = true;
        if (i == 5) { replies[1].status = 302; replies[1].location = ASSET; }
        assert(!github_download_open("1.10.0", SIZE) && opened == 2);
    }
    for (int i = 0; i < 3; ++i) {
        reset();
        url[3072] = 0;
        replies[0].location = url;
        if (i == 1) replies[0] = replies[1]; // Direct asset, no redirect.
        if (i == 2) replies[1].incomplete = true;
        github_download_t *stream = github_download_open("1.10.0", SIZE);
        assert(stream && opened == (i == 1 ? 1u : 2u));
        int total = 0, n;
        char buf[4096];
        while ((n = github_download_read(stream, buf, sizeof buf)) > 0) total += n;
        assert(i == 2 ? n < 0 : n == 0 && total == SIZE);
        github_download_close(stream);
    }
    assert(opened == closed);
    puts("GitHub download OK");
}
