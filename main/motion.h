#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"

// Call once after board_init, before drawing the first screen.
void motion_start(i2c_master_bus_handle_t bus);

// Call from the LVGL context, with the display lock held.
void motion_touch(bool down);
bool motion_is_locked(void);
// Toggle between fixed and automatic. Returns false if saving the mode failed.
bool motion_toggle_lock(void);
