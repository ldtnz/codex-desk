#include "watch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define VIEW(s) assert(watch_view(&w, now).phase == (s))
static void details(void)
{
    const int64_t now = 1798500408;
    watch_t w = {
        .forecast = {.updated=now, .last_reset=now-90000, .signal_at=now-60, .target=now+120, .post={.id="101"}},
        .timeline = {.updated=now, .announced=now-90000, .observed=now-90000,
                     .post={.id="100", .text="prior"}, .preview_at=now-60, .preview={.id="101", .text="forecast"}}
    };
    view_t v = watch_view(&w,now);
    detail_t d = watch_details(&w,v);
    assert(v.phase == EXPECTED && d.signal && d.announced == now-60 && !d.extra);
    assert(!d.original && !strcmp(d.text, "forecast"));
    w.cached = (post_t){.id="100", .text="wrong ID", .original=true};
    w.cached_at = now-60;
    d = watch_details(&w,v);
    assert(!d.original && !strcmp(d.text, "forecast"));
    w.cached = (post_t){.id="101", .text="correct", .original=true};
    w.cached_extra = true;
    d = watch_details(&w,v);
    assert(!d.original && !strcmp(d.text, "forecast"));
    w.cached_extra = false;
    d = watch_details(&w,v);
    assert(d.original && !strcmp(d.text, "correct"));
    d = watch_details(&w,watch_view(&w,now+120));
    assert(d.signal && d.original && d.announced == now-60);
    w.timeline.announced = now;
    w.timeline.post = (post_t){.id="102", .text="new event"};
    v = watch_view(&w,now);
    d = watch_details(&w,v);
    assert(v.phase == VERIFYING && !d.signal && d.announced == now);
    assert(!d.original && !strcmp(d.text, "new event"));
    w.timeline.observed = now;
    w.timeline.observed_at = now+20;
    v = watch_view(&w,now+20);
    d = watch_details(&w,v);
    assert(v.phase == OBSERVED && v.target == now+20 && d.announced == now);
    assert(!d.original && !strcmp(d.text, "new event"));
    w.timeline.banked_state=1;
    w.timeline.banked_at=now+30;
    w.timeline.banked=(post_t){.text="credit"};
    d = watch_details(&w,watch_view(&w,now+30));
    assert(d.extra && !d.signal && d.announced == now+30 && !strcmp(d.text,"credit"));
    w.timeline.banked_state=0;
    w.forecast.updated=w.timeline.updated=now+86400;
    v=watch_view(&w,now+86400);
    d=watch_details(&w,v);
    assert(v.phase == QUIET && !d.extra && !d.signal && d.announced == now);
    assert(!d.original && !strcmp(d.text, "new event"));
    w.forecast.last_reset=now+86000;
    w.forecast.observed_at=now+86030;
    v=watch_view(&w,now+86400);
    d=watch_details(&w,v);
    assert(v.phase == OBSERVED && !d.announced && !d.text);
    w.forecast.source_at=now+86000;
    w.forecast.confirmed=(post_t){.id="103", .text="latest", .original=true};
    d=watch_details(&w,v);
    assert(d.announced == now+86000 && d.original && !strcmp(d.text,"latest"));
}

int main(void)
{
    watch_t w = {0};
    int64_t now = 1798500408;
    VIEW(SEARCHING);
    forecast_t f = {.updated=now, .last_reset=now-90000, .p24=95, .p48=99};
    assert(watch_forecast(&w, f, now));
    VIEW(QUIET);
    f.signal_at = now - 60;
    f.target = now + 120;
    assert(watch_forecast(&w, f, now));
    VIEW(EXPECTED);
    now += 120;
    VIEW(VERIFYING);
    timeline_t t = {.updated=now, .announced=now, .observed=now-90000};
    assert(watch_timeline(&w,t,now));
    VIEW(VERIFYING);
    t.observed = now;
    t.observed_at = now;
    assert(watch_timeline(&w,t,now));
    VIEW(OBSERVED);
    assert(!watch_timeline(&w, (timeline_t){.updated=now-1}, now));
    assert(!watch_forecast(&w, (forecast_t){.updated=now+120}, now));
    VIEW(OBSERVED);
    now += 361;
    VIEW(STALE);
    w = (watch_t){0};
    f.updated = now;
    f.signal_at = now-20;
    f.target = now+1000;
    f.last_reset = f.observed_at = now-5;
    assert(watch_forecast(&w,f,now));
    VIEW(OBSERVED);
    t = (timeline_t){.updated=now, .banked_at=now, .banked_state=1};
    assert(watch_timeline(&w,t,now));
    VIEW(EXPECTED);
    t.banked_state=2;
    assert(watch_timeline(&w,t,now));
    VIEW(VERIFYING);
    t.banked_state=3;
    assert(watch_timeline(&w,t,now));
    VIEW(OBSERVED);
    assert(watch_view(&w,now).extra);
    details();
    puts("watch OK");
}
