#include "boot_button.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    // One long press fires while still down. Even a failed download followed
    // by a long hold cannot start another install or enter Wi-Fi setup.
    boot_key_t key = {.mode = KEY_INSTALL, .start_ms = 123};
    assert(boot_sample(&key, true, 123) == KEY_NONE);
    assert(boot_sample(&key, true, 622) == KEY_NONE);
    assert(boot_sample(&key, true, 623) == KEY_HINT_INSTALL);
    assert(boot_sample(&key, true, 2122) == KEY_NONE);
    assert(boot_sample(&key, true, 2123) == KEY_START_INSTALL);
    for (int ms = 2143; ms < 30000; ms += 20)
        assert(boot_sample(&key, true, ms) == KEY_NONE);
    assert(boot_sample(&key, false, 30000) == KEY_NONE && key.mode == KEY_UP);

    key = (boot_key_t){.mode = KEY_INSTALL};
    assert(boot_sample(&key, false, 1999) == KEY_DISMISS && key.mode == KEY_UP);
    key = (boot_key_t){.mode = KEY_INSTALL};
    assert(boot_sample(&key, false, 2000) == KEY_START_INSTALL && key.mode == KEY_UP);
    key = (boot_key_t){.mode = KEY_WIFI};
    assert(boot_sample(&key, true, 500) == KEY_HINT_WIFI);
    assert(boot_sample(&key, true, 2000) == KEY_NONE);
    assert(boot_sample(&key, false, 2999) == KEY_DISMISS);
    key = (boot_key_t){.mode = KEY_WIFI};
    assert(boot_sample(&key, true, 500) == KEY_HINT_WIFI);
    assert(boot_sample(&key, true, 3000) == KEY_NONE);
    assert(boot_sample(&key, false, 3100) == KEY_START_WIFI);
    key = (boot_key_t){.mode = KEY_APPROVE};
    assert(boot_sample(&key, false, 150) == KEY_CONFIRM);
    key = (boot_key_t){.mode = KEY_APPROVE};
    assert(boot_sample(&key, true, 2200) == KEY_NONE);
    assert(boot_sample(&key, false, 3500) == KEY_NONE);
    puts("BOOT timing OK");
}
