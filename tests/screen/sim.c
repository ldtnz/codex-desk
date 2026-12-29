#include "sim.h"
#include "lvgl.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { WIDTH = 320, HEIGHT = 172 };
static lv_color_t buffer[WIDTH * 40];
static unsigned char pixels[HEIGHT][1 + WIDTH * 3]; // Each row starts with PNG filter 0.
static time_t clock_seconds;
static uint32_t remainder_ms;

uint8_t sim_brightness;
void board_set_brightness(uint8_t percent) { assert(percent <= 100); sim_brightness = percent; }

bool sim_motion_down, sim_motion_fail;
unsigned sim_motion_saves;
static bool locked;

void motion_touch(bool down)
{
    assert(sim_motion_down != down);
    sim_motion_down = down;
}

bool motion_toggle_lock(void)
{
    assert(sim_motion_down);
    sim_motion_saves++;
    if (sim_motion_fail) return false;
    locked = !locked;
    return true;
}

bool motion_is_locked(void) { return locked; }

void sim_set_time(time_t instant)
{
    clock_seconds = instant;
    remainder_ms = 0;
}

time_t sim_time(time_t *out)
{
    if (out) *out = clock_seconds;
    return clock_seconds;
}

void sim_advance(uint32_t milliseconds)
{
    while (milliseconds) {
        uint32_t step = milliseconds < 5 ? milliseconds : 5;
        remainder_ms += step;
        clock_seconds += remainder_ms / 1000;
        remainder_ms %= 1000;
        milliseconds -= step;
        lv_tick_inc(step);
        lv_timer_handler();
    }
}

static void flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *colors)
{
    assert(area->x1 >= 0 && area->x2 < WIDTH && area->y1 >= 0 && area->y2 < HEIGHT);
    for (int y = area->y1; y <= area->y2; y++) {
        for (int x = area->x1; x <= area->x2; x++) {
            lv_color32_t c = {.full = lv_color_to32(*colors++)};
            pixels[y][1 + x * 3] = c.ch.red;
            pixels[y][2 + x * 3] = c.ch.green;
            pixels[y][3 + x * 3] = c.ch.blue;
        }
    }
    lv_disp_flush_ready(drv);
}

uint32_t sim_rows_crc(unsigned first, unsigned last)
{
    assert(first <= last && last < HEIGHT);
    lv_refr_now(NULL);
    return crc32(0, pixels[first], (last - first + 1) * sizeof pixels[0]);
}

static void write_u32(FILE *f, uint32_t n)
{
    unsigned char bytes[4] = {n >> 24, n >> 16, n >> 8, n};
    fwrite(bytes, 1, 4, f);
}

static void chunk(FILE *f, const char *type, const unsigned char *data, size_t size)
{
    write_u32(f, size);
    fwrite(type, 1, 4, f);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (size) {
        fwrite(data, 1, size, f);
        crc = crc32(crc, data, size);
    }
    write_u32(f, crc);
}

void screenshot(const char *name)
{
    lv_refr_now(NULL);
    char path[256];
    assert(strlen(name) < 220 && !strchr(name, '/'));
    snprintf(path, sizeof(path), ".work/sim/%s.png", name);
    FILE *f = fopen(path, "wb");
    assert(f);
    fwrite("\211PNG\r\n\032\n", 1, 8, f);
    const unsigned char ihdr[] = {0, 0, WIDTH >> 8, WIDTH & 255, 0, 0, 0, HEIGHT, 8, 2, 0, 0, 0};
    chunk(f, "IHDR", ihdr, sizeof(ihdr));
    uLongf size = compressBound(sizeof(pixels));
    Bytef *compressed = malloc(size);
    assert(compressed && compress(compressed, &size, (Bytef *)pixels, sizeof(pixels)) == Z_OK);
    chunk(f, "IDAT", compressed, size);
    free(compressed);
    chunk(f, "IEND", NULL, 0);
    assert(!ferror(f) && fclose(f) == 0);
    puts(path);
}

int main(void)
{
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    lv_init();
    static lv_disp_draw_buf_t draw;
    static lv_disp_drv_t drv;
    lv_disp_draw_buf_init(&draw, buffer, NULL, WIDTH * 40);
    lv_disp_drv_init(&drv);
    drv.hor_res = WIDTH;
    drv.ver_res = HEIGHT;
    drv.draw_buf = &draw;
    drv.flush_cb = flush;
    assert(lv_disp_drv_register(&drv));
    scenarios();
    return 0;
}
