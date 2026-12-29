#include "orientation.h"
#include <assert.h>
#include <stdio.h>

static void steady(orientation_t *s, float ax, uint32_t start, uint32_t duration)
{
    for (uint32_t elapsed = 0; elapsed < duration; elapsed += 20)
        assert(!orientation_sample(s, ax, start + elapsed));
}

static void test_direction(bool native_270)
{
    orientation_t s = {.native_270 = native_270};
    float upside_down = native_270 ? -1.0f : 1.0f;
    orientation_set_mode(&s, 255);
    assert(!s.locked && !s.flipped);
    steady(&s, -upside_down, 0, 1000);
    steady(&s, 0, 1000, 1000);
    steady(&s, upside_down, 2000, 400);
    steady(&s, 0, 2400, 600);

    // Gaps in the sample stream and a short touch both restart the hold interval.
    steady(&s, upside_down, 3200, 500);
    steady(&s, upside_down, 4000, 500);
    orientation_touch(&s, true);
    steady(&s, upside_down, 4500, 200);
    orientation_touch(&s, false);
    steady(&s, upside_down, 4700, 600);
    assert(orientation_sample(&s, upside_down, 5300) && s.flipped);

    // Lock just as the sensor is about to rotate back. Preserve the first touch's direction.
    steady(&s, -upside_down, 6000, 600);
    orientation_touch(&s, true);
    steady(&s, -upside_down, 6600, 5000);
    assert(s.flipped && !s.locked);
    uint8_t saved = orientation_next_mode(&s);
    assert(saved == (native_270 ? ORIENT_90 : ORIENT_270));
    orientation_set_mode(&s, saved);
    orientation_touch(&s, false);
    steady(&s, -upside_down, 11600, 3000);
    assert(s.locked && s.flipped);

    // Restore before receiving any IMU sample. A change of native build keeps the same physical side.
    orientation_t restart = {.native_270 = native_270};
    orientation_set_mode(&restart, saved);
    assert(restart.locked && restart.flipped);
    orientation_t alternate = {.native_270 = !native_270};
    orientation_set_mode(&alternate, saved);
    assert(alternate.locked && !alternate.flipped);

    // Unlock while the device is held the other way up. Wait for release and fresh stable samples.
    orientation_touch(&restart, true);
    steady(&restart, -upside_down, 0, 5000);
    assert(orientation_next_mode(&restart) == ORIENT_AUTO);
    orientation_set_mode(&restart, ORIENT_AUTO);
    steady(&restart, -upside_down, 5000, 1200);
    assert(!restart.locked && restart.flipped);
    orientation_touch(&restart, false);
    steady(&restart, -upside_down, UINT32_MAX - 299, 600);
    assert(orientation_sample(&restart, -upside_down, 300) && !restart.flipped);
    assert(orientation_next_mode(&restart) == (native_270 ? ORIENT_270 : ORIENT_90));
}

int main(void)
{
    test_direction(false);
    test_direction(true);
    puts("orientation OK");
}
