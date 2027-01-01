#include "screen/sim.h"
#include "boot_button.h"
#include "ui.h"
#include "lvgl.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

extern bool sim_motion_down, sim_motion_fail;
extern unsigned sim_motion_saves;
bool motion_is_locked(void);

static lv_indev_drv_t pointer;
static bool down;
static lv_point_t finger = {80, 80}; // Inside the QR code during setup.

static void read_touch(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    (void)drv;
    data->point = finger;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void touch(bool pressed)
{
    down = pressed;
    lv_indev_read_timer_cb(pointer.read_timer);
    assert(sim_motion_down == pressed);
}

static void tap(void)
{
    touch(true);
    sim_advance(100);
    touch(false);
}

static void swipe(int start, int end)
{
    finger = (lv_point_t){start,80};
    touch(true);
    sim_advance(60);
    finger.x = end;
    touch(true);
    sim_advance(60);
    touch(false);
    finger.x = 80;
}

static void burst(unsigned count)
{
    bool was_open = ui_details_visible();
    for (unsigned i=0; i<count; ++i) {
        if (i) sim_advance(75);
        tap();
        assert(ui_details_visible() == was_open);
    }
}

static void double_tap(void)
{
    burst(2);
    sim_advance(420);
}

// On a static screen, catch even a temporary brightness overlay as well as a
// delayed double tap after the gesture recognition interval has elapsed.
static void four_taps_ignored(void)
{
    const uint32_t before = sim_rows_crc(0,171);
    const bool details = ui_details_visible();
    const uint8_t level = sim_brightness;
    burst(4);
    for (unsigned i=0; i<=5; ++i) {
        if (i) sim_advance(100);
        assert(sim_brightness == level && ui_details_visible() == details);
        assert(sim_rows_crc(0,171) == before);
    }
}

static void boot_update(void)
{
    const uint32_t idle = sim_rows_crc(0,171);
    ui_boot(BOOT_SCREEN_HOLD);
    const uint32_t hold = sim_rows_crc(0,130);
    const uint32_t bar = sim_rows_crc(141,146);
    sim_advance(500);
    assert(sim_rows_crc(0,130) == hold && sim_rows_crc(141,146) != bar);
    screenshot("boot-update");
    ui_boot(BOOT_SCREEN_IDLE);
    assert(sim_rows_crc(0,171) == idle);

    ui_boot(BOOT_SCREEN_HOLD);
    sim_advance(BOOT_UPDATE_MS - BOOT_UPDATE_HINT_MS);
    ui_ota(OTA_SCREEN_DOWNLOAD,0);
    const uint32_t download = sim_rows_crc(0,55);
    const uint32_t empty = sim_rows_crc(56,171);
    sim_advance(1700);
    assert(sim_rows_crc(0,55) == download && sim_rows_crc(56,171) == empty);
    ui_ota(OTA_SCREEN_DOWNLOAD,63);
    assert(sim_rows_crc(0,55) == download && sim_rows_crc(56,171) != empty);
    screenshot("ota-download");
    ui_ota(OTA_SCREEN_RECEIVE,63);
    assert(sim_rows_crc(0,55) != download);
    four_taps_ignored();
    ui_ota(OTA_SCREEN_IDLE,0);
    assert(sim_rows_crc(0,171) == idle);

    ui_release("1234567890.1234567890.123456789");
    ui_boot(BOOT_SCREEN_HOLD);
    assert(sim_rows_crc(0,130) != hold);
    ui_ota(OTA_SCREEN_DOWNLOAD,100);
    assert(sim_rows_crc(0,55) != download);
    ui_ota(OTA_SCREEN_IDLE,0);
    ui_release("");
    ui_boot(BOOT_SCREEN_WIFI);
    assert(sim_rows_crc(0,130) != hold);
    screenshot("boot-wifi");
    ui_boot(BOOT_SCREEN_IDLE);
}

static void schedule(void)
{
    // Test the local clock after both CET and CEST offsets take effect.
    for (int month=0; month<=6; month+=6) {
        struct tm date = {.tm_year = 127, .tm_mon = month, .tm_mday = 5, .tm_isdst = -1};
        time_t midnight = mktime(&date);
        sim_set_time(midnight-10);
        watch_t w = {.forecast.updated = midnight-10};
        ui_update(&w, LINK_UP);
        double_tap();
        assert(ui_details_visible());
        swipe(240,120);
        assert(sim_brightness == 40);
        sim_set_time(midnight-1);
        sim_advance(1100);
        assert(sim_brightness == 2);
        w.forecast.signal_at = midnight;
        w.forecast.updated = midnight;
        ui_update(&w, LINK_UP);
        assert(!ui_details_visible() && sim_brightness == 2);
        w.timeline = (timeline_t){.updated = midnight, .announced = midnight, .observed = midnight};
        ui_update(&w, LINK_UP);
        sim_advance(3400);
        assert(sim_brightness == 2);
        four_taps_ignored();

        time_t morning = midnight + 8*3600;
        sim_set_time(morning-90);
        w.forecast.updated = w.timeline.updated = morning-90;
        ui_update(&w, LINK_UP);
        double_tap();
        swipe(20,120);
        assert(ui_details_visible() && sim_brightness == 52);
        sim_advance(1600);
        four_taps_ignored();
        sim_set_time(morning-1);
        sim_advance(100);
        assert(sim_brightness == 52);
        ui_ota_confirm(true);
        sim_advance(1100);
        assert(sim_brightness == 100);
        ui_ota_confirm(false);
        double_tap();
        assert(!ui_details_visible());
    }
}

void scenarios(void)
{
    // Synthetic events and setup values keep screenshots independent of real accounts.
    time_t now = 1798554315;
    sim_set_time(0);
    ui_init();
    assert(sim_brightness == 2);
    sim_set_time(now);
    lv_indev_drv_init(&pointer);
    pointer.type = LV_INDEV_TYPE_POINTER;
    pointer.read_cb = read_touch;
    lv_indev_t *input = lv_indev_drv_register(&pointer);
    assert(input);
    watch_t w = {0};
    ui_update(&w, LINK_WIFI);
    sim_advance(500);
    screenshot("wifi");
    const uint32_t first_logo = sim_rows_crc(0,125);
    sim_advance(440);
    assert(sim_rows_crc(0,125) != first_logo);
    const uint32_t wifi_footer = sim_rows_crc(154,171);
    sim_advance(8400);
    assert(sim_rows_crc(154,171) == wifi_footer);
    sim_set_time(now);
    assert(sim_brightness == 100);
    w.forecast = (forecast_t){ .p24 = 11, .p48 = 20, .updated = now, .last_reset = now - 85000 };
    w.timeline = (timeline_t){ .updated = now, .announced = now - 85000, .observed = now - 85000 };
    ui_update(&w, LINK_UP);
    sim_advance(300);
    screenshot("wifi-connected");
    sim_advance(350);
    screenshot("quiet");
    const uint32_t header = sim_rows_crc(0,55);
    const uint32_t listening = sim_rows_crc(55,171);
    ui_update(&w, LINK_RETRY);
    assert(sim_rows_crc(55,171) == listening);
    ui_update(&w, LINK_LIMIT);
    assert(sim_rows_crc(55,171) == listening);
    sim_set_time(now+361);
    sim_advance(100);
    assert(sim_rows_crc(55,171) != listening);
    screenshot("expired");
    sim_set_time(now);
    ui_update(&w, LINK_UP);
    assert(sim_rows_crc(55,171) == listening);
    ui_release("1.3.4");
    boot_update();
    ui_release("1.3.4");
    assert(!strcmp(ui_latest(),"1.3.4") && sim_rows_crc(0,55) != header);
    screenshot("update");
    double_tap();
    assert(ui_details_visible());
    screenshot("update-details");
    const uint32_t post = sim_rows_crc(118,171);
    const uint32_t update = sim_rows_crc(85,117);
    ui_release("1234567890.1234567890.123456789");
    assert(sim_rows_crc(118,171) == post);
    ui_release("");
    assert(!*ui_latest() && sim_rows_crc(85,117) != update && sim_rows_crc(118,171) == post);
    double_tap();
    assert(!ui_details_visible() && sim_rows_crc(0,55) == header);
    swipe(240,80);
    tap();
    sim_advance(420);
    assert(!ui_details_visible() && sim_brightness == 100);
    burst(3);
    sim_advance(450);
    assert(!ui_details_visible() && sim_brightness == 100);
    four_taps_ignored();
    tap();
    assert(!ui_details_visible());
    sim_advance(420);
    tap();
    assert(!ui_details_visible());
    sim_advance(420);
    double_tap();
    assert(ui_details_visible());
    screenshot("quiet-details");
    // A quick swipe must not count as one of the taps. Vertical movement
    // and a long pause mid-swipe must not trigger the rotation lock.
    swipe(220,100);
    tap();
    sim_advance(420);
    assert(ui_details_visible() && sim_brightness == 40);
    assert(sim_rows_crc(118,171) == post);
    screenshot("swipe");
    sim_advance(1600);
    four_taps_ignored();
    touch(true);
    finger.y = 140;
    touch(true);
    finger.x = 220;
    touch(true);
    touch(false);
    assert(sim_brightness == 40);
    finger.y = 80;
    touch(true);
    finger.x = 20;
    touch(true);
    assert(sim_brightness == 2);
    sim_advance(3100);
    assert(sim_motion_saves == 0 && sim_brightness == 2);
    finger.x = 36;
    touch(true);
    assert(sim_brightness == 10);
    finger.x = 300;
    touch(true);
    assert(sim_brightness == 100);
    touch(false);
    finger.x = 80;
    double_tap();
    assert(!ui_details_visible() && sim_brightness == 100);
    // History loaded after a restart should not replay a long-past reset.
    watch_t history = w;
    history.timeline.announced = history.timeline.observed = now - 940;
    history.timeline.observed_at = now - 910;
    ui_update(&history,LINK_UP);
    uint32_t historical = sim_rows_crc(0,171);
    sim_advance(970);
    assert(sim_rows_crc(0,171) == historical);
    sim_set_time(now);
    w.forecast.signal_at = now - 120;
    strcpy(w.forecast.post.text, "Reset expected at 16:00.");
    w.timeline.preview_at = w.forecast.signal_at;
    ui_update(&w, LINK_UP);
    screenshot("signal");
    w.forecast.banked_signal = true;
    ui_update(&w, LINK_UP);
    screenshot("banked");
    w.forecast.banked_signal = false;
    w.forecast.target = now + 2085 + 86400;
    w.forecast.deadline = true;
    ui_update(&w, LINK_UP);
    screenshot("deadline");
    w.forecast.target -= 86400;
    w.forecast.deadline = false;
    ui_update(&w, LINK_UP);
    screenshot("expected");
    const uint32_t timer = sim_rows_crc(55, 126);
    const uint32_t scheduled_time = sim_rows_crc(128, 171);
    ui_update(&w, LINK_RETRY);
    assert(sim_rows_crc(55,126) == timer);
    sim_advance(1100);
    screenshot("ticking");
    assert(sim_rows_crc(55, 126) != timer);
    assert(sim_rows_crc(128, 171) == scheduled_time);
    ui_update(&w, LINK_UP);
    assert(sim_brightness == 100);
    double_tap();
    assert(ui_details_visible());
    screenshot("summary");
    const uint32_t summary = sim_rows_crc(48,85);
    swipe(240,80);
    screenshot("brightness");
    assert(sim_brightness == 20 && sim_rows_crc(48,85) != summary);
    sim_advance(1600);
    assert(sim_brightness == 20 && sim_rows_crc(48,85) == summary);
    strcpy(w.forecast.post.text, "Reset planned for 16:00.");
    w.forecast.post.original = true;
    ui_update(&w, LINK_UP);
    screenshot("pre-details");
    strcpy(w.forecast.post.text, "Reset planned for 16:00. We will post an update when it goes live.");
    ui_update(&w, LINK_UP);
    assert(!ui_scroll_offset());
    sim_advance(4700);
    assert(ui_scroll_offset() > 0);
    screenshot("pre-scroll");
    int saved_scroll = ui_scroll_offset();
    ui_ota_confirm(true);
    screenshot("ota-confirm");
    const uint32_t confirmation = sim_rows_crc(0,171);
    sim_advance(16000);
    four_taps_ignored();
    assert(sim_brightness == 20 && sim_rows_crc(0,171) == confirmation);
    ui_ota_confirm(false);
    // At most one 35 ms refresh interval of rounding at 38 px/s.
    assert(ui_details_visible() && abs(saved_scroll - ui_scroll_offset()) <= 2);
    double_tap();
    assert(!ui_details_visible());
    now = w.forecast.target;
    sim_set_time(now - 1);
    w.forecast.updated = w.timeline.updated = now - 1;
    ui_update(&w, LINK_UP);
    assert(watch_view(&w, sim_time(NULL)).phase == EXPECTED);
    const uint32_t expected_background = sim_rows_crc(0, 0);
    sim_advance(1100); // Cross zero without a network update.
    screenshot("waiting");
    assert(watch_view(&w, sim_time(NULL)).phase == VERIFYING);
    assert(sim_rows_crc(0, 0) != expected_background);
    w.timeline.announced = w.timeline.observed = now;
    sim_set_time(now += 120);
    w.timeline.observed_at = w.timeline.updated = now;
    strcpy(w.timeline.post.text, "The reset is live.");
    w.timeline.post.original = true;
    ui_update(&w, LINK_UP);
    sim_advance(910);
    screenshot("wave");
    const uint32_t wave = sim_rows_crc(0,171);
    sim_advance(1440);
    screenshot("check");
    const uint32_t tick = sim_rows_crc(0,171);
    assert(sim_brightness == 20 && tick != wave);
    sim_advance(1100);
    screenshot("detected");
    const uint32_t observed = sim_rows_crc(0,171);
    assert(tick != observed);
    ui_update(&w, LINK_UP);
    sim_advance(970);
    assert(sim_rows_crc(0,171) == observed);
    // Refining the observation time for the same announcement is not a
    // second reset. Both times are in the same display minute.
    w.timeline.observed_at += 2;
    w.timeline.updated = sim_time(NULL);
    ui_update(&w, LINK_UP);
    sim_advance(970);
    assert(sim_rows_crc(0,171) == observed);
    assert(!ui_details_visible() && sim_brightness == 20);
    four_taps_ignored();
    double_tap();
    assert(ui_details_visible());
    screenshot("details");
    swipe(80,240);
    assert(sim_brightness == 100);
    strcpy(w.timeline.post.text, "The reset is live. We have seen it on the accounts we monitor.");
    ui_update(&w, LINK_UP);
    sim_advance(5000);
    screenshot("scroll");
    assert(ui_details_visible() && ui_scroll_offset() > 0);
    sim_advance(26000);
    assert(!ui_details_visible());
    memset(w.timeline.post.text, 'W', sizeof(w.timeline.post.text)-1);
    ui_update(&w, LINK_UP);
    double_tap();
    sim_advance(16000);
    assert(ui_details_visible() && ui_scroll_offset() > 0);
    double_tap();
    assert(!ui_details_visible());
    assert(!sim_motion_saves);
    touch(true);
    sim_advance(2999);
    touch(false);
    assert(!sim_motion_saves);
    touch(true);
    sim_advance(2500);
    lv_indev_wait_release(input); // Force LV_EVENT_PRESS_LOST.
    touch(false);
    sim_advance(700);
    assert(!sim_motion_saves);

    const uint32_t before_lock = sim_rows_crc(0,55);
    touch(true);
    sim_advance(1500);
    screenshot("lock-progress");
    sim_advance(1499);
    assert(!sim_motion_saves);
    sim_advance(1);
    touch(true);
    assert(motion_is_locked() && sim_motion_saves == 1);
    screenshot("lock-feedback");
    sim_advance(5500);
    touch(false);
    sim_advance(2000);
    assert(motion_is_locked() && sim_motion_saves == 1);
    screenshot("locked");
    assert(sim_rows_crc(0,55) == before_lock);
    ui_release("1.3.3");
    screenshot("locked-update");
    assert(sim_rows_crc(0,55) != before_lock);
    ui_release("");
    sim_motion_fail = true;
    touch(true);
    sim_advance(5500);
    touch(false);
    sim_motion_fail = false;
    assert(motion_is_locked() && sim_motion_saves == 2);
    screenshot("lock-failed");
    sim_advance(2000);
    schedule();
    ui_update(&(watch_t){0}, LINK_RETRY);
    screenshot("error");
    ui_show_setup("Desk-DEMO", "example-only");
    screenshot("setup");
    const uint32_t portal = sim_rows_crc(0,171);
    ui_ota(OTA_SCREEN_RECEIVE,64);
    screenshot("ota-receive");
    assert(portal != sim_rows_crc(0,171));
    ui_ota(OTA_SCREEN_VERIFY,100);
    screenshot("ota-verify");
    ui_ota(OTA_SCREEN_REBOOT,100);
    screenshot("ota-reboot");
    ui_ota(OTA_SCREEN_ERROR,0);
    screenshot("ota-error");
    ui_ota(OTA_SCREEN_IDLE,0);
    assert(portal == sim_rows_crc(0,171));
    touch(true);
    sim_advance(1500);
    screenshot("setup-progress");
    sim_advance(1500);
    touch(false);
    assert(!motion_is_locked() && sim_motion_saves == 3);
    screenshot("setup-unlocked");
}
