#include "ui.h"
#include "boot_button.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"
#include "fonts/desk_display.h"

#ifdef DESK_HOST
#include <assert.h>
void board_set_brightness(uint8_t percent);
void motion_touch(bool down);
bool motion_toggle_lock(void);
bool motion_is_locked(void);
#else
#include "board.h"
#include "motion.h"
#endif

LV_FONT_DECLARE(desk_mono_11)
#define MONO (&desk_mono_11)
#define S14 (&lv_font_montserrat_14)
#define S18 (&desk_body)

enum {
    BLUE = 0x4541f5, GOLD = 0xffbd36, VIOLET = 0xc2acf9, MINT = 0x63efbb,
    DARK = 0x101619, WHITE = 0xfafaff, INK = 0x111410, MUTED = 0xadc0c2,
    PEACH = 0xffab97, LINE = 0x45535b
};

// Copy is shared by the status view, the connection and reset animations, and the details.
static const struct {
    const char *search, *clock, *sync, *error, *expired, *retry;
    const char *silence, *listening, *odds, *expected, *extra, *by, *at, *unknown;
    const char *pending, *unverified, *confirmed, *sample, *available, *incoming;
    const char *signal, *announcement, *last, *seen, *summary, *missing, *none;
    const char *boot, *scan, *lock, *unlock, *locked, *unlocked, *save_failed;
    const char *update, *verify, *restart, *failed, *confirm, *approve, *hold, *download;
} copy = {
    .search = "Joining Wi-Fi", .clock = "Setting the time", .sync = "Checking for resets",
    .error = "No data", .expired = "Stale data", .retry = "Retrying automatically",
    .silence = "No reset announced", .listening = "Listening", .odds = "Odds",
    .expected = "Reset expected", .extra = "Banked reset", .by = "By", .at = "At",
    .unknown = "Time not announced", .pending = "Verifying", .unverified = "Waiting for confirmation",
    .confirmed = "Reset detected", .sample = "On monitored accounts",
    .available = "Available", .incoming = "Coming soon",
    .signal = "Signal", .announcement = "Announced", .last = "Last reset", .seen = "Detected",
    .summary = "Summary", .missing = "No text available", .none = "None",
    .boot = "Wi-Fi setup", .scan = "Scan QR code", .lock = "Lock rotation",
    .unlock = "Unlock rotation", .locked = "Rotation locked", .unlocked = "Auto rotation",
    .save_failed = "Save failed", .update = "Firmware update", .verify = "Checking signature",
    .restart = "Restarting", .failed = "Update failed", .confirm = "Update?", .approve = "Press BOOT to confirm",
    .hold = "Hold to update", .download = "Downloading"
};
static watch_t current;
static link_t link_state;
static view_t view;
static bool details, setup;
static boot_screen_t holding;
static uint32_t opened, boot_started;
static int64_t notified[2];
static char latest[32];
static time_t clock_now;
static lv_obj_t *screen;

enum { HINT_MS = 500, LOCK_MS = 3000, RESULT_MS = 1800, TAP_MS = 380, SWIPE_PX = 12,
       POST_WIDTH = 280, POST_SPEED = 38, PAUSE_MS = 1500,
       NIGHT_LEVEL = 2, DAY_LEVEL = 100, DIM_LEVEL = 20, RAMP_MS = 380, LEVEL_MS = 1480,
       ARRIVAL_MS = 570, WAVE_MS = 3330 };
static struct {
    bool down, ignored, can_open, sliding;
    lv_point_t origin;
    unsigned taps;
    uint32_t started, released, last_tap;
    const char *result;
} press;
static struct {
    bool showing;
    uint8_t level, target, from, restore;
    time_t checked_minute;
    int period;
    uint32_t started;
} backlight = {.level = NIGHT_LEVEL, .target = NIGHT_LEVEL};
static struct {
    enum { STILL, CONNECTING, ARRIVING, CELEBRATING } kind;
    uint32_t started, frame, background;
    const char *status;
    int64_t announcement;
    bool was_waiting;
} effect;
static struct {
    ota_screen_t state;
    bool confirm;
    int percent;
    uint32_t started;
} ota;

static struct {
    char text[sizeof(((post_t *)0)->text)];
    int width, offset;
    uint32_t duration;
} scroll;
static const lv_area_t strip = {20, 118, 299, 158};
static const lv_area_t details_level = {0, 48, 319, 85};
static const lv_area_t caption_level = {0, 126, 319, 171};

#ifdef DESK_HOST
bool ui_details_visible(void) { return details; }
int ui_scroll_offset(void) { return scroll.offset; }
#endif

static void rect(lv_draw_ctx_t *ctx, int x, int y, int w, int h, int r, uint32_t color)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = r;
    lv_area_t a = {x, y, x + w - 1, y + h - 1};
    lv_draw_rect(ctx, &d, &a);
}

static int width(const lv_font_t *font, const char *s, int tracking)
{
    return lv_txt_get_width(s, strlen(s), font, tracking, LV_TEXT_FLAG_NONE);
}

static void type(lv_draw_ctx_t *ctx, int x, int baseline, const lv_font_t *font,
                 uint32_t color, int tracking, const char *s)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = font;
    d.flag = LV_TEXT_FLAG_EXPAND;
    d.color = lv_color_hex(color);
    d.letter_space = tracking;
    int y = baseline - font->line_height + font->base_line;
#ifdef DESK_HOST
    if (font != &desk_post) assert(x >= 0 && x + width(font, s, tracking) <= 320);
#endif
    lv_area_t box = {x, y, 319, y + font->line_height - 1};
    lv_draw_label(ctx, &d, &box, s, NULL);
}

static void right(lv_draw_ctx_t *ctx, int baseline, uint32_t ink, const char *s)
{
    type(ctx, 300 - width(S18, s, 0), baseline, S18, ink, 0, s);
}

static void logo(lv_draw_ctx_t *ctx, int x, int y, bool compact, uint32_t color)
{
    static const lv_img_dsc_t big = {
        .header = { .cf=LV_IMG_CF_ALPHA_8BIT, .w=36, .h=36 }, .data_size=36*36, .data=symbol_36
    };
    static const lv_img_dsc_t small = {
        .header = { .cf=LV_IMG_CF_ALPHA_8BIT, .w=26, .h=26 }, .data_size=26*26, .data=symbol_26
    };
    int size = compact ? 26 : 36;
    lv_area_t box = {x, y, x + size - 1, y + size - 1};
    lv_draw_img_dsc_t img;
    lv_draw_img_dsc_init(&img);
    img.recolor = lv_color_hex(color);
    lv_draw_img(ctx, &img, &box, compact ? &small : &big);
}

static void centered(lv_draw_ctx_t *ctx, int baseline, const lv_font_t *font,
                     uint32_t ink, const char *s)
{
    type(ctx, 160 - width(font, s, 0) / 2, baseline, font, ink, 0, s);
}

// Animation time is sampled once per frame, shared by every 40-line DMA strip.
// The C6 has no floating-point unit. Interpolation uses 8 fractional bits.
static int ease256(uint32_t t, uint32_t start, uint32_t end)
{
    if (t <= start) return 0;
    if (t >= end) return 256;
    int u = (t - start) * 256 / (end - start);
    return (u * u * (768 - 2 * u) + 32768) >> 16;
}

static uint32_t shade(uint32_t a, uint32_t b, int amount)
{
    if (amount <= 0) return a;
    if (amount >= 256) return b;
    return lv_color_to32(lv_color_mix(lv_color_hex(b),lv_color_hex(a),amount)) & 0xffffff;
}

// One alpha mask in flash, bilinear sampling directly into the clipped RGB565
// buffer. No large temporary texture, per-frame allocation or image cache churn.
static void draw_cloud(lv_draw_ctx_t *ctx, int cx, int cy, int size)
{
    const int left = cx - size / 2, top = cy - size / 2;
    const lv_area_t box = {left, top, left + size - 1, top + size - 1};
    lv_area_t clip;
    if (!_lv_area_intersect(&clip, ctx->clip_area, &box)) return;
    const lv_area_t *buf = ctx->buf_area;
    const int stride = lv_area_get_width(buf);
    const lv_color_t white = lv_color_hex(WHITE);
    int step = 80 * 256 / size;
    for (int y = clip.y1; y <= clip.y2; ++y) {
        int v = (y - top) * step + step / 2 - 128;
        int y1 = v >> 8, y2 = LV_MIN(y1 + 1, 79), ty = v & 255;
        const uint8_t *a = symbol_80 + y1 * 80, *b = symbol_80 + y2 * 80;
        lv_color_t *pixel = (lv_color_t *)ctx->buf + (y - buf->y1) * stride + clip.x1 - buf->x1;
        for (int x = clip.x1; x <= clip.x2; ++x, ++pixel) {
            int u = (x - left) * step + step / 2 - 128;
            int x1 = u >> 8, x2 = LV_MIN(x1 + 1, 79), tx = u & 255;
            int p = a[x1] * (256 - tx) + a[x2] * tx;
            int q = b[x1] * (256 - tx) + b[x2] * tx;
            int alpha = (p * (256 - ty) + q * ty + 32768) >> 16;
            if (alpha) *pixel = lv_color_mix(white, *pixel, alpha);
        }
    }
}

static void line_segment(lv_draw_ctx_t *ctx, int x, int y, int end_x, int end_y,
                         int weight, uint32_t ink)
{
    lv_point_t a = {x, y}, b = {end_x, end_y};
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(ink);
    d.width = weight;
    d.round_start = d.round_end = true;
    lv_draw_line(ctx, &d, &a, &b);
}

static bool updating(void) { return ota.confirm || ota.state != OTA_SCREEN_IDLE; }

static void release_header(lv_draw_ctx_t *ctx, const char *action)
{
    char label[56];
    snprintf(label,sizeof label,"%s %s",action,latest);
    if (width(S18,label,0) <= 236) {
        right(ctx,40,WHITE,label);
    } else {
        // Even a 31-character version fits beside the logo on a line of its own.
        right(ctx,31,WHITE,action);
        type(ctx,300-width(MONO,latest,0),49,MONO,WHITE,0,latest);
    }
}

static void progress(lv_draw_ctx_t *ctx, int percent, uint32_t track)
{
    rect(ctx,20,141,280,6,3,track);
    if (percent) rect(ctx,20,141,(percent * 28 + 5) / 10,6,3,WHITE);
}

static void draw_update_hold(lv_draw_ctx_t *ctx)
{
    rect(ctx,0,0,320,172,0,DARK);
    logo(ctx,20,17,false,WHITE);
    release_header(ctx,"Firmware");
    const lv_font_t *font = width(&desk_title,copy.hold,-1) <= 286 ? &desk_title : &desk_compact;
    type(ctx,18,116,font,WHITE,-1,copy.hold);
    uint32_t elapsed = lv_tick_elaps(boot_started);
    progress(ctx,LV_MIN(elapsed,BOOT_UPDATE_MS)*100/BOOT_UPDATE_MS,LINE);
}

static void draw_ota(lv_draw_ctx_t *ctx)
{
    bool failure = ota.state == OTA_SCREEN_ERROR;
    uint32_t ink = failure ? INK : WHITE;
    rect(ctx,0,0,320,172,0,failure ? PEACH : BLUE);
    if (ota.confirm || failure) {
        logo(ctx,20,17,false,ink);
        right(ctx,40,ink,copy.update);
        if (failure) centered(ctx,114,S18,ink,copy.failed);
        else {
            type(ctx,18,119,&desk_title,ink,-1,copy.confirm);
            type(ctx,20,149,S18,ink,0,copy.approve);
        }
    } else if (ota.state == OTA_SCREEN_RECEIVE || ota.state == OTA_SCREEN_DOWNLOAD) {
        logo(ctx,20,17,false,ink);
        if (ota.state == OTA_SCREEN_DOWNLOAD) release_header(ctx,copy.download);
        else right(ctx,40,ink,copy.update);
        char label[12];
        snprintf(label,sizeof label,"%d%%",ota.percent);
        type(ctx,18,116,&desk_hero,ink,-1,label);
        progress(ctx,ota.percent,0x7976f9);
    } else {
        draw_cloud(ctx,160,68,64);
        centered(ctx,141,S18,WHITE,ota.state == OTA_SCREEN_VERIFY ? copy.verify : copy.restart);
    }
}

static void draw_download(lv_draw_ctx_t *ctx, int x, int y, uint32_t ink)
{
    line_segment(ctx,x,y,x,y+9,2,ink);
    line_segment(ctx,x-4,y+5,x,y+9,2,ink);
    line_segment(ctx,x+4,y+5,x,y+9,2,ink);
    line_segment(ctx,x-6,y+13,x+6,y+13,2,ink);
}

static bool live(void)
{
    // A missed request does not invalidate a still-fresh reset or countdown.
    // watch_view rechecks the relevant source timestamps on every refresh.
    bool usable = link_state == LINK_UP || link_state == LINK_RETRY || link_state == LINK_LIMIT;
    return usable && view.phase != STALE && view.phase != SEARCHING && !holding;
}

static uint32_t paper(void)
{
    if (setup || holding) return DARK;
    if (effect.kind == CONNECTING || effect.kind == ARRIVING) return BLUE;
    if (!live()) return link_state == LINK_LIMIT || link_state == LINK_RETRY || view.phase == STALE ? PEACH : DARK;
    switch (view.phase) {
        case QUIET: return BLUE;
        case EXPECTED: return GOLD;
        case VERIFYING: return VIOLET;
        case OBSERVED: return MINT;
        default: return DARK;
    }
}

static uint32_t foreground(uint32_t bg) { return bg == DARK || bg == BLUE ? WHITE : INK; }

static bool feedback_active(void)
{
    return press.result || (press.down && !press.ignored && !press.sliding &&
                            lv_tick_elaps(press.started) >= HINT_MS);
}

static void set_level(int level)
{
    if (backlight.level != level) board_set_brightness(backlight.level = level);
}

// The first synchronized time chooses a level. Manual changes then last until
// the next local midnight or 08:00, even across a daylight-saving transition.
static void schedule_level(time_t now)
{
    if (now < 1735689600 || now / 60 == backlight.checked_minute) return;
    backlight.checked_minute = now / 60;
    struct tm local;
    localtime_r(&now, &local);
    bool day = local.tm_hour >= 8;
    int period = 2 * (local.tm_year * 366 + local.tm_yday) + day;
    if (backlight.period == period) return;
    backlight.period = period;
    backlight.restore = 0;
    backlight.target = day ? DAY_LEVEL : NIGHT_LEVEL;
    if (press.sliding && press.down) press.ignored = true;
    if (backlight.showing) {
        backlight.showing = false;
        lv_obj_invalidate(screen);
    }
}

static void refresh_level(void)
{
    int target = backlight.target;
    if (backlight.showing) {
        uint32_t age = lv_tick_elaps(backlight.started);
        if (age <= RAMP_MS) {
            int amount = ease256(age,0,RAMP_MS);
            target = (backlight.from * (256 - amount) + target * amount + 128) >> 8;
        }
        bool done = age >= LEVEL_MS;
        if (done || target != backlight.level) {
            lv_obj_invalidate_area(screen,details ? &details_level : &caption_level);
        }
        if (done) backlight.showing = false;
    }
    set_level(target);
}

static void draw_level(lv_draw_ctx_t *ctx)
{
    uint32_t bg = paper(), ink = foreground(bg);
    // Keep the post readable while adjusting brightness in the details view.
    int x = setup ? 162 : 0, cx = setup ? 180 : 31, cy = details ? 67 : 144;
    const lv_area_t *area = details ? &details_level : &caption_level;
    int y = setup ? 133 : area->y1;
    rect(ctx,x,y,320-x,area->y2-y+1,0,bg);
    rect(ctx,cx-6,cy-6,12,12,6,ink);
    for (int i=0; i<360; i+=45) {
        int dx = lv_trigo_sin(i+90), dy = lv_trigo_sin(i);
        line_segment(ctx,cx+dx*9/32767,cy+dy*9/32767,
                     cx+dx*12/32767,cy+dy*12/32767,2,ink);
    }
    int left = setup ? 198 : 55, length = setup ? 67 : 187;
    rect(ctx,left,cy-3,length,6,3,shade(bg,ink,56));
    rect(ctx,left,cy-3,LV_MAX(2,(length*backlight.level+50)/100),6,3,ink);
    char n[8];
    snprintf(n,sizeof n,"%d%%",backlight.level);
    if (setup) type(ctx,310-width(S14,n,0),149,S14,ink,0,n);
    else right(ctx,cy+6,ink,n);
}

// Replace the caption, leaving the title or the pairing QR visible.
static void draw_feedback(lv_event_t *event)
{
    if (updating() || holding) return;
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    if (!feedback_active()) {
        if (backlight.showing) draw_level(ctx);
        return;
    }
    uint32_t bg = paper(), ink = foreground(bg);
    int x = setup ? 162 : 0, y = setup ? 136 : details ? 85 : 128;
    int w = 320 - x;
    rect(ctx, x, y, w, 172 - y, 0, bg);
    const char *message = press.result;
    if (!message) {
        message = motion_is_locked() ? copy.unlock : copy.lock;
        uint32_t elapsed = lv_tick_elaps(press.started);
        if (elapsed > LOCK_MS) elapsed = LOCK_MS;
        uint32_t track = lv_color_to32(lv_color_mix(lv_color_hex(ink),lv_color_hex(bg),60));
        rect(ctx, x + 20, 161, w - 40, 3, 1, track);
        rect(ctx, x + 20, 161, (w - 40) * elapsed / LOCK_MS, 3, 1, ink);
    }
    const lv_font_t *font = setup ? S14 : S18;
    if (width(font, message, 0) > w - 6) font = MONO;
    type(ctx, setup ? x + (w - width(font, message, 0)) / 2 : 20,
         press.result ? 151 : 150, font, ink, 0, message);
}

static void refresh_feedback(void)
{
    if (press.result) {
        if (press.down || lv_tick_elaps(press.released) < RESULT_MS) return;
        press.result = NULL;
    } else if (!feedback_active()) return;
    const lv_area_t area = {0, setup ? 136 : details ? 85 : 128, 319, 171};
    lv_obj_invalidate_area(screen, &area);
}

static void stamp(char *s, size_t size, time_t instant, bool date)
{
    if (instant < 1735689600) {
        snprintf(s, size, "%s", date ? copy.none : "--:--");
        return;
    }
    struct tm local;
    localtime_r(&instant, &local);
    strftime(s, size, date ? "%d %b  %H:%M" : "%H:%M", &local);
}

static bool same_day(time_t a, time_t b)
{
    struct tm x, y;
    localtime_r(&a,&x);
    localtime_r(&b,&y);
    return x.tm_year == y.tm_year && x.tm_yday == y.tm_yday;
}

// Freeze scrolling for the first lineful, then show the entire text once before closing.
static void prepare_post(bool reset)
{
    detail_t d = watch_details(&current, view);
    const char *text = d.text ? d.text : copy.missing;
    if (!reset && !strcmp(scroll.text, text)) return;
    snprintf(scroll.text, sizeof scroll.text, "%s", text);
    scroll.width = width(&desk_post, scroll.text, 0);
    scroll.offset = 0;
    int distance = scroll.width - POST_WIDTH;
    scroll.duration = distance <= 0 ? 0 : (uint32_t)distance * 1000 / POST_SPEED;
    opened = lv_tick_get();
}

static void draw_details(lv_draw_ctx_t *ctx, uint32_t ink)
{
    detail_t d = watch_details(&current, view);
    char at[32], value[64];
    stamp(at, sizeof at, d.announced, true);
    logo(ctx,20,16,true,ink);
    type(ctx,57,35,S18,ink,0,view.phase == QUIET ? copy.last : d.signal ? copy.signal : copy.announcement);
    right(ctx,35,ink,at);
    const char *label = NULL;
    if (view.phase == QUIET && watch_fresh(current.forecast.updated, clock_now)) {
        label = copy.odds;
        snprintf(value,sizeof value,"24h  %d%%    48h  %d%%",current.forecast.p24,current.forecast.p48);
    } else if (view.phase == OBSERVED && !view.extra && view.target) {
        label = copy.seen;
        stamp(value,sizeof value,view.target,true);
    } else if ((view.phase == EXPECTED || view.phase == VERIFYING) && view.target) {
        label = view.deadline ? copy.by : copy.expected;
        stamp(value,sizeof value,view.target,true);
    }
    if (label) {
        type(ctx,20,73,S18,ink,0,label);
        right(ctx,73,ink,value);
    } else {
        const char *status = view.extra ? copy.extra : view.phase == VERIFYING ? copy.unverified :
            view.phase == EXPECTED ? copy.unknown : view.phase == OBSERVED ? copy.sample : copy.silence;
        type(ctx,20,73,S18,ink,0,status);
    }
    type(ctx,20,112,&desk_small,ink,0,!d.text || d.original ? "Post" : copy.summary);
    if (*latest) {
        snprintf(value,sizeof value,"Update %s",latest);
        const char *notice = width(&desk_small,value,0) <= 170 ? value : "Update available";
        int x = 300-width(&desk_small,notice,0);
        draw_download(ctx,x-17,99,ink);
        type(ctx,x,112,&desk_small,ink,0,notice);
    }
    const lv_area_t *old_clip = ctx->clip_area;
    lv_area_t clip;
    if (!_lv_area_intersect(&clip, old_clip, &strip)) return;
    ctx->clip_area = &clip;
    type(ctx,20-scroll.offset,146,&desk_post,ink,0,scroll.text);
    ctx->clip_area = old_clip;
}

static void draw_body(lv_draw_ctx_t *ctx, uint32_t ink, int shift)
{
    if (*latest) draw_download(ctx,74,28,ink);

    char at[32], note[80], timestamp[32], headline[48];
    stamp(at,sizeof at,clock_now,false);
    const char *top = at, *hero, *caption;
    const lv_font_t *font = &desk_hero;
    int baseline = 119, tracking = -1;
    if (!live()) {
        hero = holding ? copy.boot : link_state == LINK_WIFI ? copy.search : link_state == LINK_TIME ? copy.clock :
            view.phase == STALE ? copy.expired : link_state == LINK_LIMIT || link_state == LINK_RETRY ? copy.error : copy.sync;
        caption = holding || link_state == LINK_WIFI || link_state == LINK_TIME ? "" : copy.retry;
    } else if (view.phase == QUIET) {
        hero = copy.listening;
        caption = copy.silence;
    } else if (view.phase == VERIFYING) {
        hero = view.extra ? copy.extra : copy.pending;
        caption = view.extra ? copy.incoming : copy.unverified;
    } else if (view.phase == OBSERVED) {
        hero = view.extra ? copy.extra : copy.confirmed;
        font = &desk_title;
        caption = view.extra ? copy.available : copy.sample;
        if (!view.extra && view.target) {
            stamp(timestamp,sizeof timestamp,view.target,!same_day(clock_now,view.target));
            snprintf(note,sizeof note,"%s %s",copy.at,timestamp);
            caption = note;
        }
    } else if (view.target > clock_now) {
        top = view.extra ? copy.extra : copy.expected;
        int64_t sec = view.target - clock_now;
        snprintf(headline, sizeof headline, "%02d:%02d:%02d",
                 (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
        hero = headline;
        font = &desk_time;
        tracking = -2;
        baseline = 117;

        struct tm local;
        time_t target = view.target;
        localtime_r(&target, &local);
        strftime(timestamp, sizeof timestamp, same_day(target, clock_now) ?
                 "%H:%M" : "%H:%M   ·   %d %b", &local);
        snprintf(note, sizeof note, "%s%s%s", view.deadline ? copy.by : "",
                 view.deadline ? " " : "", timestamp);
        caption = note;
    } else {
        hero = view.extra ? copy.extra : copy.expected;
        font = &desk_title;
        caption = copy.unknown;
    }
    right(ctx,40,ink,top);
    if (width(font,hero,tracking)>286) font = &desk_title;
    if (width(font,hero,tracking)>286) font = &desk_compact;
    type(ctx,18,baseline+shift,font,ink,tracking,hero);
    type(ctx,20,149+shift,width(S18,caption,0) <= 284 ? S18 : &desk_small,ink,0,caption);
}

static void draw_connection(lv_draw_ctx_t *ctx)
{
    uint32_t t = effect.frame;
    int arrival = effect.kind == ARRIVING ? ease256(t,0,ARRIVAL_MS) : 0;
    int phase = t % 1650;
    int size = 70 + 5 * (32767 - lv_trigo_sin(90 + phase*360/1650)) / 32767;
    for (int i=0; i<2; ++i) {
        int step = (phase + i*825 + 132) % 1650;
        int opacity = (256 - ease256(step,0,1485)) * (256 - arrival) / 1024;
        if (step < 150 || !opacity) continue;
        int radius = 37 + step*40/1650;
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = LV_RADIUS_CIRCLE;
        d.bg_opa = LV_OPA_TRANSP;
        d.border_color = lv_color_hex(shade(BLUE,WHITE,opacity));
        d.border_width = 2;
        lv_area_t box = {160-radius,66-radius,159+radius,65+radius};
        lv_draw_rect(ctx,&d,&box);
    }
    draw_cloud(ctx,160-122*arrival/256,66-31*arrival/256,size-(size-36)*arrival/256);
    if (arrival < 128) {
        rect(ctx,70,126,180,31,9,BLUE);
        centered(ctx,147,S18,shade(WHITE,BLUE,arrival*2),effect.status);
    } else {
        draw_body(ctx,shade(BLUE,WHITE,2*arrival-256),0);
    }
}

// Each column has three moving crests. Draw the visible portion of each band
// once, blending its leading pixel against the previous color.
static void draw_wave(lv_draw_ctx_t *ctx, uint32_t t)
{
    const lv_area_t *b = ctx->buf_area, *clip = ctx->clip_area;
    const int stride = lv_area_get_width(b);
    const lv_color_t tones[] = {lv_color_hex(0x24b58a),lv_color_hex(0x33d99e),lv_color_hex(MINT)};
    int phase = t * 344 / 1160;
    int height = 220*256 - (int)t * 342 * 256 / 1160;
    for (int x=clip->x1; x<=clip->x2; ++x) {
        int y0 = height + (x-160)*256/5 + 19*lv_trigo_sin(132*x/100-phase)/128;
        int edges[] = {
            y0 - 12*256 + 7*lv_trigo_sin(109*x/100-phase+52)/128,
            y0 + 6*256,
            y0 + 27*256 + 10*lv_trigo_sin(126*x/100-phase+92)/128
        };
        for (int i=0; i<3; ++i) {
            int y = edges[i] >> 8;
            int end = i == 2 ? clip->y2 : LV_MIN(clip->y2,edges[i+1] >> 8);
            for (int j=LV_MAX(y,clip->y1); j<=end; ++j) {
                lv_color_t *p = (lv_color_t *)ctx->buf + (j-b->y1)*stride + x-b->x1;
                *p = j == y ? lv_color_mix(tones[i],*p,255-(edges[i]&255)) : tones[i];
            }
        }
    }
}

static void draw_reset(lv_draw_ctx_t *ctx)
{
    uint32_t t = effect.frame;
    if (t < 1600) {
        rect(ctx,0,0,320,172,0,effect.background);
        if (effect.was_waiting && t < 840) {
            uint32_t ink = shade(INK,VIOLET,ease256(t,360,840));
            char at[32];
            stamp(at,sizeof at,clock_now,false);
            logo(ctx,20,17,false,ink);
            if (*latest) draw_download(ctx,74,28,ink);
            right(ctx,40,ink,at);
            type(ctx,18,119,&desk_hero,ink,-1,copy.pending);
            type(ctx,20,149,S18,ink,0,copy.unverified);
        }
        if (t >= 440) draw_wave(ctx,t-440);
        return;
    }
    rect(ctx,0,0,320,172,0,MINT);
    if (t < 3040) {
        int first = ease256(t,1630,1850), second = ease256(t,1840,2200);
        int pop = ease256(t,2110,2270) - ease256(t,2270,2490);
        int fade = ease256(t,2770,3040);
        int k = 256 + pop*9/100 - fade*12/100;
        uint32_t ink = shade(INK,MINT,fade);
        int x0=160-45*k/256, y0=85, x1=160-13*k/256, y1=86+30*k/256;
        int x2=160+46*k/256, y2=86-32*k/256;
        if (first) line_segment(ctx,x0,y0,x0+first*(x1-x0)/256,y0+first*(y1-y0)/256,12,ink);
        if (second) line_segment(ctx,x1,y1,x1+second*(x2-x1)/256,y1+second*(y2-y1)/256,12,ink);
    } else {
        int show = ease256(t,3040,WAVE_MS);
        uint32_t ink = shade(MINT,INK,show);
        logo(ctx,20,17,false,ink);
        draw_body(ctx,ink,10-show*10/256);
    }
}

static void draw(lv_event_t *event)
{
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    if (updating()) { draw_ota(ctx); return; }
    if (setup) {
        logo(ctx,170,5,true,WHITE);
        return;
    }
    if (holding == BOOT_SCREEN_HOLD) { draw_update_hold(ctx); return; }
    if (effect.kind == CELEBRATING) { draw_reset(ctx); return; }
    uint32_t bg = paper(), ink = foreground(bg);
    rect(ctx,0,0,320,172,0,bg);
    if (effect.kind == CONNECTING || effect.kind == ARRIVING) { draw_connection(ctx); return; }
    if (details) { draw_details(ctx,ink); return; }
    logo(ctx,20,17,false,ink);
    draw_body(ctx,ink,0);
}

// Wait one inter-tap interval before committing a double tap, so a four-tap
// gesture never opens the post. A three-tap burst expires without acting.
static void finish_taps(void)
{
    if (!press.taps || lv_tick_elaps(press.last_tap) <= TAP_MS) return;
    unsigned taps = press.taps;
    press.taps = 0;
    if (taps != 2 || !press.can_open || !live() || setup || updating()) return;
    effect.kind = STILL;
    backlight.showing = false;
    details = !details;
    if (details) prepare_post(true);
    lv_obj_invalidate(screen);
}

static void advance_effect(view_t next, bool celebrate)
{
    unsigned prev = effect.kind;
    bool connecting = link_state == LINK_WIFI || link_state == LINK_TIME || link_state == LINK_SYNC;
    if (holding || details) effect.kind = STILL;
    else if (connecting) {
        effect.kind = CONNECTING;
        effect.status = link_state == LINK_TIME ? copy.clock :
            link_state == LINK_SYNC ? copy.sync : copy.search;
    }
    else if (!live()) effect.kind = STILL;
    else if (celebrate) effect.kind = CELEBRATING;
    else if (prev == CONNECTING && next.phase == QUIET) effect.kind = ARRIVING;
    else if ((prev == CELEBRATING && (next.phase != OBSERVED || next.extra)) ||
             (prev == ARRIVING && next.phase != QUIET) || prev == CONNECTING) effect.kind = STILL;
    if (prev != effect.kind || celebrate) {
        effect.started = lv_tick_get();
        if (effect.kind == CELEBRATING && !effect.was_waiting) effect.started -= 440;
    }
    effect.frame = lv_tick_elaps(effect.started);
    if ((effect.kind == CELEBRATING && effect.frame >= WAVE_MS) ||
        (effect.kind == ARRIVING && effect.frame >= ARRIVAL_MS)) effect.kind = STILL;
    if (prev == CONNECTING && effect.kind == CONNECTING) {
        const lv_area_t pulse = {64,0,255,171};
        lv_obj_invalidate_area(screen,&pulse);
    } else if (prev != effect.kind || effect.kind != STILL) lv_obj_invalidate(screen);
}

static void refresh(lv_timer_t *timer)
{
    time_t now = time(NULL);
    if (!setup) schedule_level(now);
    refresh_level();
    if (updating()) return;
    if (holding == BOOT_SCREEN_HOLD) {
        const lv_area_t bar = {20,141,299,146};
        lv_obj_invalidate_area(screen,&bar);
    }
    refresh_feedback();
    if (setup) {
        if (!press.down) finish_taps();
        return;
    }
    view_t next = watch_view(&current, now);
    bool changed = next.phase != view.phase || next.event != view.event;
    bool celebrate = false;
    if (link_state == LINK_UP && (next.phase == EXPECTED || next.phase == OBSERVED)) {
        int kind = next.phase == OBSERVED;
        if (next.event > notified[kind]) {
            notified[kind] = next.event;
            // The same observed event can gain a precise detection timestamp
            // on a later poll. Its announcement is unchanged in that case.
            int64_t source = watch_details(&current,next).announced;
            bool duplicate = kind && !next.extra && source && source == effect.announcement;
            if (!duplicate) {
                details = false;
                press.taps = 0;
                backlight.showing = false;
                if (kind && !next.extra) {
                    effect.announcement = source;
                    effect.was_waiting = view.phase == VERIFYING && !view.extra;
                    effect.background = effect.was_waiting ? VIOLET : paper();
                    // A recent observation can be discovered on boot. Older
                    // history still appears, without replaying the animation.
                    bool pending = (effect.was_waiting || (view.phase == EXPECTED && !view.extra)) &&
                                   next.event >= view.event;
                    celebrate = watch_fresh(next.event,now) || pending;
                }
            }
        }
    }
    view = next;
    if (changed) press.can_open = false;
    if (!press.down) finish_taps();
    if (details) {
        if (changed || !live()) {
            details = false;
            changed = true;
        } else {
            if (!timer) prepare_post(false);
            uint32_t elapsed = lv_tick_elaps(opened);
            if (!press.down && lv_tick_elaps(press.released) >= 15000 &&
                elapsed >= PAUSE_MS + scroll.duration + 3600) {
                details = false;
                changed = true;
            } else if (elapsed > PAUSE_MS && scroll.duration) {
                uint32_t moving = elapsed - PAUSE_MS;
                int px = moving >= scroll.duration ? scroll.width - POST_WIDTH :
                    (int)(moving * POST_SPEED / 1000);
                if (scroll.offset != px) {
                    scroll.offset = px;
                    lv_obj_invalidate_area(screen, &strip);
                }
            }
        }
    }
    advance_effect(next,celebrate);
    if (changed || !timer || (now / 60 != clock_now / 60 && !details)) {
        lv_obj_invalidate(screen);
    } else if (clock_now != now && !details && live() && view.phase == EXPECTED && view.target) {
        const lv_area_t countdown = {0, 55, 319, 126};
        lv_obj_invalidate_area(screen, &countdown);
    }
    clock_now = now;
}

static void track_swipe(lv_event_t *ev)
{
    lv_point_t point;
    lv_indev_get_point(lv_event_get_indev(ev), &point);
    int dx = point.x - press.origin.x, dy = point.y - press.origin.y;
    if (!press.sliding) {
        if (LV_ABS(dx) < SWIPE_PX && LV_ABS(dy) < SWIPE_PX) return;
        press.taps = 0;
        lv_obj_invalidate(screen);
        if (!details || LV_ABS(dx) <= LV_ABS(dy)) {
            press.ignored = true;
            return;
        }
        press.sliding = true;
    }
    if (!details) return;
    // Two pixels per percent. Keep the odd pixel for the next sample and
    // discard excess travel at either limit so reversing always feels direct.
    backlight.started = lv_tick_get();
    int step = dx / 2;
    if (!step) return;
    press.origin.x += 2 * step;
    backlight.showing = true;
    backlight.restore = 0;
    backlight.from = backlight.target = LV_CLAMP(NIGHT_LEVEL, backlight.level + step, DAY_LEVEL);
    refresh_level();
}

static void touch(lv_event_t *ev)
{
    lv_event_code_t code = lv_event_get_code(ev);
    if (code == LV_EVENT_PRESSED && !press.down) {
        finish_taps();
        motion_touch(true);
        press.down = true;
        press.ignored = updating() || holding;
        press.sliding = false;
        lv_indev_get_point(lv_event_get_indev(ev), &press.origin);
        press.started = lv_tick_get();
        if (press.result) lv_obj_invalidate(screen);
        press.result = NULL;
    }
    if (press.down && !press.ignored && !press.result && code == LV_EVENT_PRESSING)
        track_swipe(ev);
    // Process a held touch only with fresh input. A timer may precede a cancelled press.
    if (press.down && !press.ignored && !press.sliding && !press.result &&
        (code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED)
        && lv_tick_elaps(press.started) >= LOCK_MS) {
        if (!motion_toggle_lock()) press.result = copy.save_failed;
        else press.result = motion_is_locked() ? copy.locked : copy.unlocked;
        lv_obj_invalidate(screen);
    }
    if (press.down && (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)) {
        motion_touch(false);
        press.down = false;
        press.released = lv_tick_get();
        if (code == LV_EVENT_PRESS_LOST || lv_tick_elaps(press.started) >= TAP_MS)
            press.taps = 0;
        if (lv_tick_elaps(press.started) >= HINT_MS) lv_obj_invalidate(screen);
    }
    if (code != LV_EVENT_SHORT_CLICKED || press.ignored || press.sliding || press.result || updating() ||
        lv_tick_elaps(press.started) >= TAP_MS) return;
    finish_taps();
    if (!press.taps) press.can_open = live() && !setup;
    press.last_tap = lv_tick_get();
    if (++press.taps < 4) return;
    press.taps = 0;
    if (backlight.restore) {
        backlight.target = backlight.restore;
        backlight.restore = 0;
    } else {
        backlight.restore = backlight.target;
        backlight.target = DIM_LEVEL;
    }
    backlight.showing = true;
    backlight.started = press.last_tap;
    backlight.from = backlight.level;
    lv_obj_invalidate(screen);
}

void ui_release(const char *version)
{
    if (!strcmp(latest,version)) return;
    snprintf(latest,sizeof latest,"%s",version);
    lv_obj_invalidate(screen);
}

const char *ui_latest(void) { return latest; }

void ui_boot(boot_screen_t state)
{
    if (state == holding) return;
    holding = state;
    if (holding == BOOT_SCREEN_HOLD) boot_started = lv_tick_get() - BOOT_UPDATE_HINT_MS;
    press.taps = 0;
    if (holding && press.down) press.ignored = true;
    press.result = NULL;
    backlight.showing = false;
    details = false;
    refresh(NULL);
}

void ui_update(const watch_t *watch, link_t link)
{
    current = *watch;
    link_state = link;
    refresh(NULL);
}

static void ota_change(bool previous)
{
    bool active = updating();
    if (active != previous) {
        // The QR and network labels are child widgets, drawn after the screen.
        // Keep them alive for a failed or cancelled update, but out of the way.
        if (setup) {
            unsigned count = lv_obj_get_child_cnt(screen);
            for (unsigned i=0; i<count; ++i) {
                lv_obj_t *child = lv_obj_get_child(screen,i);
                if (active) lv_obj_add_flag(child,LV_OBJ_FLAG_HIDDEN);
                else lv_obj_clear_flag(child,LV_OBJ_FLAG_HIDDEN);
            }
        }
        if (active) {
            holding = BOOT_SCREEN_IDLE;
            ota.started = lv_tick_get();
            if (press.down) press.ignored = true;
            press.taps = 0;
            press.result = NULL;
            effect.kind = STILL;
            backlight.showing = false;
            refresh_level();
        } else {
            if (details) opened += lv_tick_elaps(ota.started);
            refresh(NULL);
        }
    }
    lv_obj_invalidate(screen);
}

void ui_ota(ota_screen_t state, int percent)
{
    percent = LV_CLAMP(0,percent,100);
    if (!ota.confirm && state == ota.state && percent == ota.percent) return;
    bool previous = updating();
    ota.confirm = false;
    ota.state = state;
    ota.percent = percent;
    ota_change(previous);
}

void ui_ota_confirm(bool visible)
{
    if (ota.confirm == visible || ota.state != OTA_SCREEN_IDLE) return;
    bool previous = updating();
    ota.confirm = visible;
    ota_change(previous);
}

void ui_init(void)
{
    // Stay dim until the clock is synchronized to avoid a bright boot at night.
    board_set_brightness(NIGHT_LEVEL);
    screen = lv_scr_act();
    lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(DARK), 0);
    lv_obj_add_event_cb(screen, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(screen, draw_feedback, LV_EVENT_DRAW_POST, NULL);
    lv_obj_add_event_cb(screen, touch, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(screen, touch, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(screen, touch, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(screen, touch, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_add_event_cb(screen, touch, LV_EVENT_SHORT_CLICKED, NULL);
    lv_timer_create(refresh, 35, NULL);
    refresh(NULL);
}

static void label(int x, int y, const lv_font_t *font, uint32_t color, const char *s)
{
    lv_obj_t *obj = lv_label_create(screen);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_pos(obj, x, y);
    lv_label_set_text(obj, s);
}

void ui_show_setup(const char *ssid, const char *password)
{
    setup = true;
    backlight.target = DAY_LEVEL;
    refresh_level();
    effect.kind = STILL;
    lv_obj_invalidate(screen);
    lv_obj_t *paper = lv_obj_create(screen);
    lv_obj_remove_style_all(paper);
    lv_obj_set_size(paper, 148, 148);
    lv_obj_set_pos(paper, 10, 12);
    lv_obj_set_style_bg_color(paper, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(paper, LV_OPA_COVER, 0);
    lv_obj_clear_flag(paper, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *qr = lv_qrcode_create(paper, 120, lv_color_black(), lv_color_white());
    lv_obj_clear_flag(qr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(qr);
    char payload[128];
    snprintf(payload, sizeof(payload), "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
    lv_qrcode_update(qr, payload, strlen(payload));
    label(170, 36, S18, WHITE, copy.scan);
    label(170, 69, MONO, MUTED, "WI-FI");
    label(170, 84, S14, WHITE, ssid);
    label(170, 104, S14, WHITE, password);
    label(170, 139, MONO, MINT, "192.168.4.1");
}
