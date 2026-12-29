#include "lvgl.h"
#include "sim.h"
#include <assert.h>

LV_FONT_DECLARE(desk_mono_11);

void scenarios(void)
{
    const lv_font_t *fonts[] = {
        &desk_mono_11, &lv_font_montserrat_14, &lv_font_montserrat_18,
        &lv_font_montserrat_24, &lv_font_montserrat_32, &lv_font_montserrat_44
    };
    lv_obj_t *screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x101619), 0);
    for (unsigned i = 0, y = 0; i < sizeof(fonts) / sizeof(*fonts); i++) {
        lv_obj_t *line = lv_label_create(screen);
        lv_obj_set_style_text_font(line, fonts[i], 0);
        lv_obj_set_style_text_color(line, lv_color_hex(0xc9fd68), 0);
        lv_label_set_text(line, "00:12");
        lv_obj_set_pos(line, 8, y);
        y += fonts[i]->line_height;
    }
    lv_obj_t *qr = lv_qrcode_create(screen, 128, lv_color_black(), lv_color_white());
    lv_obj_align(qr, LV_ALIGN_RIGHT_MID, -12, 0);
    assert(lv_qrcode_update(qr, "demo", 4) == LV_RES_OK);
    sim_set_time(1893456000);
    sim_advance(1000);
    assert(time(NULL) == 1893456001);
    screenshot("smoke");
}
