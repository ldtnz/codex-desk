#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_jd9853.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"
#include "esp_lvgl_port.h"
#include "axs5106_touch.h"

static const char *TAG = "board";
#define LCD_HOST SPI2_HOST
#define LCD_PIXEL_CLOCK_HZ (80 * 1000 * 1000)
#define DRAW_BUFFER_LINES 40
/* The 172-pixel panel is centred in the controller's 240-column memory. */
#define PANEL_GAP 34

static i2c_master_bus_handle_t i2c = NULL;
i2c_master_bus_handle_t board_i2c(void) { return i2c; }

static void backlight_init(void)
{
    const ledc_timer_config_t timer = { .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0, .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    const ledc_channel_config_t channel = { .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .gpio_num = BOARD_LCD_BACKLIGHT, .duty = 0, .hpoint = 0 };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

void board_set_brightness(uint8_t percent)
{
    if (percent > 100) percent = 100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, (uint32_t)percent * 1023 / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

esp_err_t board_init(void)
{
    const spi_bus_config_t bus = { .sclk_io_num = BOARD_LCD_SCLK, .mosi_io_num = BOARD_LCD_MOSI, .miso_io_num = BOARD_LCD_MISO, .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = BOARD_WIDTH * DRAW_BUFFER_LINES * 2 };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI bus");

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_spi_config_t io_config = JD9853_PANEL_IO_SPI_CONFIG(BOARD_LCD_CS, BOARD_LCD_DC, NULL, NULL);
    io_config.pclk_hz = LCD_PIXEL_CLOCK_HZ;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &io), TAG, "panel IO");
    esp_lcd_panel_handle_t panel = NULL;
    const esp_lcd_panel_dev_config_t panel_config = { .reset_gpio_num = BOARD_LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel = 16 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_jd9853(io, &panel_config, &panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "panel init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), TAG, "panel invert");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(panel, 0, PANEL_GAP), TAG, "panel gap");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "panel on");

    const i2c_master_bus_config_t i2c_config = { .clk_source = I2C_CLK_SRC_DEFAULT, .i2c_port = 0, .scl_io_num = BOARD_TOUCH_SCL, .sda_io_num = BOARD_TOUCH_SDA, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = 1 };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&i2c_config, &i2c), TAG, "I2C bus");
    esp_lcd_touch_config_t touch_config = { .x_max = 172, .y_max = 320, .rst_gpio_num = BOARD_TOUCH_RST, .int_gpio_num = BOARD_TOUCH_INT };
#if CONFIG_DESK_ROTATION_270
    touch_config.flags.swap_xy = 1; touch_config.flags.mirror_x = 1; touch_config.flags.mirror_y = 1;
#else
    touch_config.flags.swap_xy = 1; touch_config.flags.mirror_x = 0; touch_config.flags.mirror_y = 0;
#endif
    esp_lcd_touch_handle_t touch = NULL;
    ESP_RETURN_ON_ERROR(axs5106_touch_new(i2c, &touch_config, &touch), TAG, "touch");

    const lvgl_port_cfg_t lvgl = { .task_priority = 4, .task_stack = 8 * 1024, .task_affinity = -1, .task_max_sleep_ms = 500, .timer_period_ms = 5 };
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl), TAG, "LVGL port");
    lvgl_port_display_cfg_t display = {
        .io_handle = io, .panel_handle = panel,
        .buffer_size = BOARD_WIDTH * DRAW_BUFFER_LINES, .double_buffer = true,
        .hres = BOARD_WIDTH, .vres = BOARD_HEIGHT, .monochrome = false,
        .flags = { .buff_dma = true },
    };
#if CONFIG_DESK_ROTATION_270
    display.rotation.swap_xy = true; display.rotation.mirror_x = false; display.rotation.mirror_y = true;
#else
    display.rotation.swap_xy = true; display.rotation.mirror_x = true; display.rotation.mirror_y = false;
#endif
    lv_disp_t *disp = lvgl_port_add_disp(&display);
    ESP_RETURN_ON_FALSE(disp, ESP_FAIL, TAG, "LVGL display");
    const lvgl_port_touch_cfg_t touch_port = { .disp = disp, .handle = touch };
    ESP_RETURN_ON_FALSE(lvgl_port_add_touch(&touch_port), ESP_FAIL, TAG, "LVGL touch");

    backlight_init();
    /* A lower backlight deepens black on this IPS panel. */
    board_set_brightness(70);
    return ESP_OK;
}
