// Exercise the production streaming installer with synthetic ESP32-C6 images.
// These stubs inject IDF validation failures without touching flash or the network.
#include "ota_stream.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_timer.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK = 4096, SIZE = BLOCK * 3, HANDLE = 123 };
static const esp_partition_t running = {0x10000, 0x300000}, target = {0x320000, 0x270000};
static const esp_app_desc_t current = {
    .magic_word = ESP_APP_DESC_MAGIC_WORD, .version = "1.3.3", .project_name = "codex-desk"
};
static struct {
    esp_image_header_t header;
    esp_image_segment_header_t segment;
    esp_app_desc_t desc;
    uint8_t rest[SIZE - 288];
} image;
_Static_assert(sizeof image == SIZE && offsetof(esp_app_desc_t, version) == 16 &&
               offsetof(esp_app_desc_t, project_name) == 48, "Unexpected ESP image layout");

enum fault { NONE, SHORT, TIMEOUT, READ_ERROR, OVERRUN, BEGIN, WRITE, SIGNATURE, META, LENGTH, BOOT };
static struct {
    enum fault fault;
    size_t read, written;
    int progress;
    bool closed, begun, aborted, verifying, ended, booted;
} state;
static ota_stream_t stream;

const esp_partition_t *esp_ota_get_running_partition(void) { return &running; }
const esp_app_desc_t *esp_app_get_description(void) { return &current; }
int64_t esp_timer_get_time(void)
{
    return state.fault == TIMEOUT && state.read > BLOCK ? 151000000 : 0;
}

static int read_image(void *context, void *dest, size_t count)
{
    assert(context == &state && !state.closed && count && count <= BLOCK);
    if (state.read >= BLOCK) {
        if (state.fault == SHORT) return 0;
        if (state.fault == READ_ERROR) return -1;
        if (state.fault == OVERRUN) return (int)count + 1;
    }
    if (count > 521) count = 521; // Partial reads, including across header fields.
    if (!state.read) count = 11;
    assert(state.read + count <= SIZE);
    memcpy(dest, (const uint8_t *)&image + state.read, count);
    state.read += count;
    return (int)count;
}

static void close_image(void *context)
{
    assert(context == &state && !state.closed);
    state.closed = true;
}

static void progress(int percent)
{
    assert(percent > state.progress && percent == (int)(state.written * 100 / SIZE));
    state.progress = percent;
}

static void verify(void)
{
    assert((!stream.close || state.closed) && state.progress == 100 && !state.verifying);
    state.verifying = true;
}

esp_err_t esp_ota_begin(const esp_partition_t *slot, size_t size, esp_ota_handle_t *handle)
{
    assert(slot == &target && size == OTA_WITH_SEQUENTIAL_WRITES);
    assert(state.read == BLOCK && !state.begun);
    if (state.fault == BEGIN) return ESP_FAIL;
    state.begun = true;
    *handle = HANDLE;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle, const void *buf, size_t count)
{
    assert(handle == HANDLE && state.begun && !state.ended && !state.aborted);
    assert(count == BLOCK && state.read == state.written + count);
    assert(!memcmp(buf, (const uint8_t *)&image + state.written, count));
    if (state.fault == WRITE && state.written) return ESP_FAIL;
    state.written += count;
    return ESP_OK;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle)
{
    assert(handle == HANDLE && state.begun && !state.aborted && !state.ended);
    state.aborted = true;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle)
{
    assert(handle == HANDLE && state.verifying && !state.aborted && !state.ended);
    state.ended = true;
    return state.fault == SIGNATURE ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_image_get_metadata(const esp_partition_pos_t *pos, esp_image_metadata_t *meta)
{
    assert(state.ended && state.fault != SIGNATURE);
    assert(pos->offset == target.address && pos->size == target.size);
    meta->image_len = state.fault == LENGTH ? BLOCK : (SIZE - BLOCK - 27);
    return state.fault == META ? ESP_FAIL : ESP_OK;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *slot)
{
    assert(state.ended && slot == &target && !state.booted);
    assert(state.fault == NONE || state.fault == BOOT);
    if (state.fault == BOOT) return ESP_FAIL;
    state.booted = true;
    return ESP_OK;
}

static void reset(enum fault fault)
{
    memset(&state, 0, sizeof state);
    state.fault = fault;
    memset(&image, 0x55, sizeof image);
    image.header.magic = ESP_IMAGE_HEADER_MAGIC;
    image.header.segment_count = 3;
    image.header.chip_id = ESP_CHIP_ID_ESP32C6;
    image.desc = current;
    strcpy(image.desc.version, "1.3.4");
    stream = (ota_stream_t){&state, read_image, close_image, progress, verify, SIZE, "1.3.4"};
}

static void check(const esp_partition_t *slot, int expected)
{
    const char *error = ota_install(&stream, slot);
    assert((expected ? error && atoi(error) == expected : !error));
    assert(state.closed == (stream.close != NULL));
    assert(state.booted == !expected);
    assert(state.begun == (state.aborted || state.ended));
    assert(state.verifying == state.ended);
    if (expected == 400 || expected == 409) assert(!state.begun);
    if (expected == 408 || state.fault == WRITE) assert(state.aborted && state.written == BLOCK);
    if (expected == 422 || !expected) assert(state.ended && state.written == SIZE);
}

int main(void)
{
    reset(NONE); check(&target, 0);
    reset(NONE); check(NULL, 400);
    reset(NONE); check(&running, 400);
    reset(NONE); stream.size--; check(&target, 400);
    reset(NONE); stream.size = target.size + BLOCK; check(&target, 400);
    reset(NONE); image.header.chip_id++; check(&target, 400);
    reset(NONE); image.header.segment_count = 0; check(&target, 400);
    reset(NONE); image.desc.magic_word = 0; check(&target, 400);
    reset(NONE); strcpy(image.desc.project_name, "other"); check(&target, 400);
    reset(NONE); strcpy(image.desc.version, "1.3.5"); check(&target, 409);
    reset(NONE); memset(image.desc.version, '9', 32); check(&target, 409);
    for (int fault = SHORT; fault <= OVERRUN; ++fault) {
        reset(fault);
        check(&target, 408);
    }
    reset(BEGIN); check(&target, 500);
    reset(WRITE); check(&target, 500);
    reset(SIGNATURE); check(&target, 422);
    reset(META); check(&target, 422);
    reset(LENGTH); check(&target, 422);
    reset(BOOT); check(&target, 500);
    // Browser uploads need no advertised release or transport close callback.
    reset(NONE); stream.version = NULL; stream.close = NULL; check(&target, 0);
    reset(NONE); stream.version = NULL; image.desc = current; check(&target, 409);
    reset(NONE); stream.version = NULL; strcpy(image.desc.version, "1.2.0"); check(&target, 409);
    puts("OTA stream OK");
}
