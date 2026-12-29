#pragma once

#include <stdint.h>
#include <time.h>

// Provide this callback in tests/scenarios.c. LVGL and the display are ready.
void scenarios(void);
void sim_set_time(time_t instant);
void sim_advance(uint32_t milliseconds);
extern uint8_t sim_brightness;
time_t sim_time(time_t *out);
uint32_t sim_rows_crc(unsigned first, unsigned last);
void screenshot(const char *name);
