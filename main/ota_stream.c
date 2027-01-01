#include "ota_stream.h"
#include "update_policy.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_timer.h"
#include <stdlib.h>

#define CHUNK 4096
#define INSTALL_TIMEOUT_US (150 * 1000000LL)

static const char *check_prefix(const uint8_t *buf, const char *version)
{
    esp_image_header_t header;
    esp_app_desc_t desc;
    memcpy(&header, buf, sizeof header);
    memcpy(&desc, buf + sizeof header + sizeof(esp_image_segment_header_t), sizeof desc);
    const esp_app_desc_t *running = esp_app_get_description();
    if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != ESP_CHIP_ID_ESP32C6 ||
        !header.segment_count || header.segment_count > ESP_IMAGE_MAX_SEGMENTS ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(desc.project_name, running->project_name, sizeof desc.project_name))
        return "400 Bad Request";
    if (!update_newer(desc.version, running->version)) return "409 Conflict";
    if (version && strcmp(desc.version, version)) return "409 Conflict";
    return NULL;
}

const char *ota_install(const ota_stream_t *stream, const esp_partition_t *slot)
{
    const char *failure = "500 Internal Server Error";
    const int64_t deadline = esp_timer_get_time() + INSTALL_TIMEOUT_US;
    esp_ota_handle_t handle = 0;
    uint8_t *buf = NULL;
    if (!slot || slot == esp_ota_get_running_partition() || !update_size(stream->size, slot->size)) {
        failure = "400 Bad Request";
        goto abort;
    }
    buf = malloc(CHUNK);
    if (!buf) goto abort;
    int percent = 0;
    for (size_t written = 0; written < stream->size; written += CHUNK) {
        size_t used = 0;
        while (used < CHUNK) {
            int n = stream->read(stream->context, buf + used, CHUNK - used);
            if (n <= 0 || (size_t)n > CHUNK - used || esp_timer_get_time() > deadline) {
                failure = "408 Request Timeout";
                goto abort;
            }
            used += n;
        }
        if (!written) {
            const char *error = check_prefix(buf, stream->version);
            if (error) { failure = error; goto abort; }
            if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &handle) != ESP_OK) goto abort;
        }
        if (esp_ota_write(handle, buf, CHUNK) != ESP_OK) goto abort;
        int progress = (int)((written + CHUNK) * 100 / stream->size);
        if (progress != percent) stream->progress(percent = progress);
    }
    // Return TLS buffers to the heap before IDF verifies the embedded signature.
    free(buf);
    if (stream->close) stream->close(stream->context);
    stream->verify();
    if (esp_ota_end(handle) != ESP_OK) return "422 Unprocessable Content";
    esp_image_metadata_t meta = {0};
    esp_partition_pos_t pos = {.offset = slot->address, .size = slot->size};
    if (esp_image_get_metadata(&pos, &meta) != ESP_OK ||
        ((meta.image_len + 4095u) & ~4095u) + 4096u != stream->size) return "422 Unprocessable Content";
    if (esp_ota_set_boot_partition(slot) != ESP_OK) return failure;
    return NULL;
abort:
    free(buf);
    if (stream->close) stream->close(stream->context);
    if (handle) esp_ota_abort(handle);
    return failure;
}
