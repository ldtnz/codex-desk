#pragma once
#include <stdint.h>
enum { ESP_IMAGE_HEADER_MAGIC = 0xe9, ESP_CHIP_ID_ESP32C6 = 13, ESP_IMAGE_MAX_SEGMENTS = 16 };
typedef struct {
    uint8_t magic, segment_count, reserved[10];
    uint16_t chip_id;
    uint8_t rest[10];
} esp_image_header_t;
typedef struct { uint32_t address, size; } esp_image_segment_header_t;
