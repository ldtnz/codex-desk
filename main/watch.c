#include "watch.h"
#include <string.h>

#define HOUR 3600
#define RECENT (3 * HOUR)
#define PENDING (24 * HOUR)

bool watch_fresh(int64_t updated, int64_t now)
{
    return updated > 0 && updated <= now + 60 && now - updated <= 360;
}

bool watch_forecast(watch_t *w, forecast_t next, int64_t now)
{
    if (!watch_fresh(next.updated, now) || next.updated < w->forecast.updated ||
        next.observed_at > next.updated + 60 || next.signal_at > next.updated + 60 || next.last_reset > next.updated + 60) return false;
    w->forecast = next;
    return true;
}

bool watch_timeline(watch_t *w, timeline_t next, int64_t now)
{
    if (!watch_fresh(next.updated, now) || next.updated < w->timeline.updated ||
        next.observed_at > next.updated + 60 || next.announced > next.updated + 60 || next.observed > next.announced ||
        next.banked_at > next.updated + 60) return false;
    w->timeline = next;
    return true;
}

static int64_t later(int64_t a, int64_t b) { return a > b ? a : b; }

view_t watch_view(const watch_t *w, int64_t now)
{
    const forecast_t *f = &w->forecast;
    const timeline_t *t = &w->timeline;
    const bool forecast = watch_fresh(f->updated, now), history = watch_fresh(t->updated, now);
    if (!forecast && !history)
        return (view_t){ .phase = f->updated || t->updated ? STALE : SEARCHING };

    // A watch, a reported announcement and an observed quota change are different facts.
    // Even an expired target or a moved last_reset_at cannot establish propagation.
    int64_t reported = later(t->announced, f->last_reset);
    int64_t measured = later(forecast ? f->observed_at : 0, history ? t->observed_at : 0);
    int64_t proven = later(measured, history ? t->observed : 0);
    reported = later(reported, proven);
    int64_t signal = forecast ? f->signal_at : 0;
    bool extra = t->banked_at > reported && t->banked_at >= signal &&
                 t->banked_state && now - t->banked_at < (t->banked_state == 3 ? RECENT : PENDING);
    if (extra) {
        if (!history) return (view_t){ .phase = STALE };
        return (view_t){ .phase = t->banked_state == 3 ? OBSERVED :
                                  t->banked_state == 2 ? VERIFYING : EXPECTED,
                         .extra = true, .event = t->banked_at };
    }
    if (signal > reported && signal > t->banked_at &&
        (now - signal < PENDING || (f->target && f->target > now))) {
        bool due = f->target && now >= f->target;
        return (view_t){ .phase = due ? VERIFYING : EXPECTED, .event = signal,
                         .target = f->target, .deadline = f->deadline, .extra = f->banked_signal };
    }
    if (reported > proven && now - reported < PENDING) {
        if (!history && !t->updated && now - reported > RECENT) return (view_t){ .phase = SEARCHING };
        if (!history && t->updated) return (view_t){ .phase = STALE };
        return (view_t){ .phase = VERIFYING, .event = reported };
    }
    if (proven && now - proven < RECENT)
        return (view_t){ .phase = OBSERVED, .event = proven,
                         .target = measured >= t->observed ? measured : 0 };
    if (!forecast) return (view_t){ .phase = f->updated ? STALE : SEARCHING };
    return (view_t){ .phase = QUIET };
}

// A summary can be replaced only by the original for this same record.
// A conflicting explicit ID is stronger evidence than a shared timestamp.
static void include_post(detail_t *d, const post_t *p)
{
    if (d->id && *p->id && strcmp(d->id, p->id)) return;
    if (!d->id && *p->id) d->id = p->id;
    if (*p->text && (!d->text || (!d->original && p->original))) {
        d->text = p->text;
        d->original = p->original;
    }
}

detail_t watch_details(const watch_t *w, view_t view)
{
    const forecast_t *f = &w->forecast;
    const timeline_t *t = &w->timeline;
    detail_t d = {.extra = view.extra};
    if (view.phase == STALE || view.phase == SEARCHING) return d;
    if (view.extra && view.event && view.event == t->banked_at) {
        d.announced = t->banked_at;
        include_post(&d, &t->banked);
    } else if ((view.phase == EXPECTED || view.phase == VERIFYING) &&
               view.event && view.event == f->signal_at && view.event > t->announced) {
        d.announced = f->signal_at;
        d.signal = true;
        include_post(&d, &f->post);
        if (d.announced == t->preview_at && d.extra == t->preview_extra)
            include_post(&d, &t->preview);
    } else if (view.phase == QUIET) {
        // Only a dated record can supply an announcement. A later last_reset_at
        // alone cannot justify reusing an older record's post.
        if (t->announced && t->announced >= f->last_reset) {
            d.announced = t->announced;
            include_post(&d, &t->post);
        }
    } else if (view.event && (view.event == t->announced ||
               (view.phase == OBSERVED && t->announced == t->observed &&
                view.event == t->observed_at))) {
        d.announced = t->announced;
        include_post(&d, &t->post);
    }
    if (!view.extra && f->source_at && f->source_at <= f->updated + 60 &&
        ((view.phase == OBSERVED && view.event == f->observed_at) ||
         (view.phase == QUIET && f->observed_at && f->source_at >= f->last_reset))) {
        if (!d.announced) d.announced = f->source_at;
        if (d.announced == f->source_at) include_post(&d, &f->confirmed);
    }
    if (d.announced && d.announced == f->signal_at && d.extra == f->banked_signal)
        include_post(&d, &f->post);
    if (d.announced && d.announced == w->cached_at && d.extra == w->cached_extra)
        include_post(&d, &w->cached);
    return d;
}
