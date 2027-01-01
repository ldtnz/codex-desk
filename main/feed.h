#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Plain, single-line Latin text for the display. Keep IDs as strings: a
// post's 19-digit identifier cannot be represented exactly as a double.
typedef struct {
    char text[385], id[32];
    bool original;
} post_t;

typedef struct {
    int p24, p48;
    int64_t updated, last_reset, signal_at, target, observed_at, source_at;
    bool banked_signal, deadline;
    post_t post, confirmed;
} forecast_t;

// All timestamps are UTC Unix seconds. Zero denotes an absent or invalid time.
int64_t feed_utc(const char *iso);

// On failure the outputs are unchanged. Length excludes any terminating NUL.
bool feed_parse(const char *json, size_t length, forecast_t *out);

typedef struct {
    int64_t updated, announced, observed, observed_at, banked_at;
    int banked_state; // 0 absent, 1 announced, 2 arriving, 3 available
    post_t post, banked, preview;
    int64_t preview_at;
    bool preview_extra;
} timeline_t;

// The prefix may end mid-event. Observed uses the matching announcement's time.
bool feed_timeline(const char *prefix, size_t length, timeline_t *out);

// Only accept a complete matching tweet from the newest part of /api/feed.
bool feed_post(const char *prefix, size_t length, int64_t at, const char *id, post_t *out);

// Empty version means current. Leave the last known result unchanged on error.
#define RELEASE_BYTES 16384
typedef struct {
    char version[32];
    size_t size;
} release_t;

bool feed_release(const char *json, size_t length, const char *running,
                  size_t capacity, release_t *out);
