#pragma once
#include "feed.h"

typedef enum { LINK_WIFI, LINK_TIME, LINK_SYNC, LINK_UP, LINK_RETRY, LINK_LIMIT } link_t;
typedef struct {
    forecast_t forecast;
    timeline_t timeline;
    post_t cached;
    int64_t cached_at;
    bool cached_extra;
} watch_t;
typedef enum { SEARCHING, QUIET, EXPECTED, VERIFYING, OBSERVED, STALE } phase_t;

typedef struct {
    phase_t phase;
    bool extra, deadline;
    int64_t event, target; // The event's source timestamp is not the time it reached accounts.
} view_t;

typedef struct {
    int64_t announced;
    const char *text, *id; // Borrowed from watch_t. NULL if unavailable.
    bool original, signal, extra;
} detail_t;

detail_t watch_details(const watch_t *w, view_t view);

bool watch_forecast(watch_t *w, forecast_t next, int64_t now);
bool watch_timeline(watch_t *w, timeline_t next, int64_t now);
view_t watch_view(const watch_t *w, int64_t now);
bool watch_fresh(int64_t updated, int64_t now);
