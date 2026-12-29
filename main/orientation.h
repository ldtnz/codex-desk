#pragma once
#include <stdbool.h>
#include <stdint.h>

// Persist the physical landscape direction, even if the build's native orientation changes.
enum { ORIENT_AUTO, ORIENT_90, ORIENT_270 };

typedef struct {
    bool native_270;
    bool flipped;  // 180 degrees relative to the build's native direction
    bool locked, touching;
    bool seeded, pending;
    float ax;
    uint32_t last_ms, since_ms;
} orientation_t;

static inline void orientation_set_mode(orientation_t *s, uint8_t mode)
{
    s->locked = mode == ORIENT_90 || mode == ORIENT_270;
    if (s->locked) s->flipped = (mode == ORIENT_270) != s->native_270;
    s->seeded = s->pending = false;
}

static inline uint8_t orientation_next_mode(const orientation_t *s)
{
    if (s->locked) return ORIENT_AUTO;
    return s->flipped != s->native_270 ? ORIENT_270 : ORIENT_90;
}

static inline void orientation_touch(orientation_t *s, bool down)
{
    // Freeze immediately. The direction remains unchanged throughout a lock or unlock gesture.
    s->touching = down;
    s->seeded = s->pending = false;
}

// Only the vertical screen axis matters on this board. In native 90-degree landscape,
// positive accelerometer X means the panel is upside down. Ignore a flat or moving panel.
static inline bool orientation_sample(orientation_t *s, float ax, uint32_t now_ms)
{
    if (s->locked || s->touching) return false;
    if (!s->seeded || now_ms - s->last_ms > 150) {
        s->seeded = true;
        s->pending = false;
        s->ax = ax;
    } else {
        s->ax += (ax - s->ax) * 0.15f;
    }
    s->last_ms = now_ms;
    float up = s->native_270 ? -s->ax : s->ax;
    bool wanted = up > 0;
    if ((up >= -0.55f && up <= 0.55f) || wanted == s->flipped) {
        s->pending = false;
    } else if (!s->pending) {
        s->pending = true;
        s->since_ms = now_ms;
    } else if (now_ms - s->since_ms >= 600) {
        s->pending = false;
        s->flipped = wanted;
        return true;
    }
    return false;
}
