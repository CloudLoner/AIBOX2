/*
 * ST7789 8 位 i80 并口屏初始化（240x320）
 * 初始化流程与寄存器序列取自该板出厂固件所用的同一屏配置，
 * 换屏型号时必须整段重写，不要只改分辨率。
 */
#include "board.h"
#include "board_pins.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"

static const char *TAG = "board_lcd";

static esp_lcd_panel_io_handle_t s_io = NULL;
static esp_lcd_panel_handle_t  s_panel = NULL;

esp_lcd_panel_handle_t board_lcd_panel(void) { return s_panel; }
esp_lcd_panel_io_handle_t board_lcd_io(void) { return s_io; }

esp_err_t board_lcd_init(void)
{
    /* RD 脚：屏只写不读，配置成输出并拉高，避免悬空误读 */
    gpio_config_t rd = {
        .pin_bit_mask = 1ULL << PIN_LCD_RD,
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&rd), TAG, "rd pin");
    gpio_set_level(PIN_LCD_RD, 1);

    esp_lcd_i80_bus_handle_t i80_bus = NULL;
    esp_lcd_i80_bus_config_t bus_cfg = {
        .dc_gpio_num = PIN_LCD_DC,
        .wr_gpio_num = PIN_LCD_WR,
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .data_gpio_nums = {
            PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3,
            PIN_LCD_D4, PIN_LCD_D5, PIN_LCD_D6, PIN_LCD_D7,
        },
        .bus_width = 8,
        .max_transfer_bytes = LCD_H_RES * LCD_V_RES * sizeof(uint16_t),
        .dma_burst_size = 64,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_i80_bus(&bus_cfg, &i80_bus), TAG, "i80 bus");

    esp_lcd_panel_io_i80_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS,
        .pclk_hz = LCD_PCLK_HZ,
        .trans_queue_depth = 7,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_levels = {
            .dc_idle_level = 1,
            .dc_cmd_level = 0,
            .dc_dummy_level = 0,
            .dc_data_level = 1,
        },
        .flags = {
            .cs_active_high = 0,
            .pclk_active_neg = 0,
            .pclk_idle_low = 0,
        },
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i80(i80_bus, &io_cfg, &s_io), TAG, "i80 io");

    esp_lcd_panel_dev_config_t dev_cfg = {
        .reset_gpio_num = -1,               /* RST 与芯片复位复用 */
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(s_io, &dev_cfg, &s_panel), TAG, "st7789");

    ESP_ERROR_CHECK(esp_lcd_panel_reset(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(s_panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(s_panel, LCD_INVERT_COLOR));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(s_panel, LCD_OFFSET_X, LCD_OFFSET_Y));

    /* 厂商给出的 GAMMA/电源序列（逐条保留，勿删） */
    esp_lcd_panel_io_tx_param(s_io, 0xCF, (uint8_t[]){0x00, 0x83, 0x30}, 3);
    esp_lcd_panel_io_tx_param(s_io, 0xED, (uint8_t[]){0x64, 0x03, 0x12, 0x81}, 4);
    esp_lcd_panel_io_tx_param(s_io, 0xE8, (uint8_t[]){0x85, 0x01, 0x79}, 3);
    esp_lcd_panel_io_tx_param(s_io, 0xCB, (uint8_t[]){0x39, 0x2C, 0x00, 0x34, 0x02}, 5);
    esp_lcd_panel_io_tx_param(s_io, 0xF7, (uint8_t[]){0x20}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xEA, (uint8_t[]){0x00, 0x00}, 2);
    esp_lcd_panel_io_tx_param(s_io, 0xBB, (uint8_t[]){0x20}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xC3, (uint8_t[]){0x00}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xC4, (uint8_t[]){0x20}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xC5, (uint8_t[]){0x20}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xC6, (uint8_t[]){0x10}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xC7, (uint8_t[]){0xB0}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0x36, (uint8_t[]){0x60}, 1);   /* MADCTL */
    esp_lcd_panel_io_tx_param(s_io, 0x3A, (uint8_t[]){0x55}, 1);   /* RGB565 */
    esp_lcd_panel_io_tx_param(s_io, 0xB1, (uint8_t[]){0x00, 0x1B}, 2);
    esp_lcd_panel_io_tx_param(s_io, 0xF2, (uint8_t[]){0x08}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0x26, (uint8_t[]){0x01}, 1);
    esp_lcd_panel_io_tx_param(s_io, 0xE0, (uint8_t[]){
        0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44,
        0x42, 0x06, 0x0E, 0x12, 0x14, 0x17}, 14);
    esp_lcd_panel_io_tx_param(s_io, 0xE1, (uint8_t[]){
        0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54,
        0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E}, 14);
    esp_lcd_panel_io_tx_param(s_io, 0xB7, (uint8_t[]){0x07}, 1);

    ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(s_panel, LCD_SWAP_XY));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(s_panel, LCD_MIRROR_X, LCD_MIRROR_Y));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(s_panel, true));

    ESP_LOGI(TAG, "ST7789 i80 ok: %dx%d @%dMHz", LCD_H_RES, LCD_V_RES, LCD_PCLK_HZ / 1000000);
    return ESP_OK;
}
