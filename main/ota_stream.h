#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_ota_ops.h"

typedef struct {
    void *context;
    int (*read)(void *context, void *buffer, size_t max_bytes);
    void (*close)(void *context);
    void (*progress)(int percent);
    void (*verify)(void);
    size_t size;
    const char *version; // NULL for a manually selected image.
} ota_stream_t;

// Consumes and closes the stream. Returns an HTTP error or NULL on success.
const char *ota_install(const ota_stream_t *stream, const esp_partition_t *slot);
