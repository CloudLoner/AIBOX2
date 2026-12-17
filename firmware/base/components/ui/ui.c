/*
 * UI 层：LVGL 9 移植 + PSRAM 弥散光壁纸 + 安卓 6 图标 Home 桌面 + 重力自动旋转
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui.h"
#include "ui_apps.h"
#include "ui_font_cn.h"
#include "ui_pet_sprites.h"
#include "board.h"
#include "board_pins.h"
#include "sys_core.h"
#include "app_runtime.h"
#include "desk_link.h"

#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "esp_heap_caps.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ui";

#define HOME_BAR_H      24
#define CONTENT_APP_CNT 6   /* 前 6 个 App (综合/时钟/天气/监控/番茄钟/小宠) 支持上下键循环切换；单词/设置单独打开 */

static lv_display_t *s_disp = NULL;
static lv_obj_t  *s_screen = NULL;
static lv_obj_t  *s_home_bar = NULL;
static lv_obj_t  *s_home_date = NULL;
static lv_obj_t  *s_home_dot = NULL;
static lv_obj_t  *s_home_bat = NULL;
static lv_obj_t  *s_launcher = NULL;
static lv_obj_t  *s_app_layer = NULL;
static lv_obj_t  *s_toast = NULL;
static lv_timer_t *s_toast_tmr = NULL;
static lv_obj_t  *s_health_modal = NULL;
static lv_timer_t *s_health_tmr = NULL;
static char       s_health_kind[16] = {0};
static lv_obj_t  *s_ai_pill = NULL;
static lv_timer_t *s_ai_pill_tmr = NULL;
static lv_timer_t *s_modal_fx_tmr = NULL;

/* 闪烁通知状态 */
static lv_obj_t  *s_flash_card = NULL;
static lv_obj_t  *s_flash_ttl  = NULL;
static lv_obj_t  *s_flash_sub  = NULL;
static uint32_t   s_flash_col_top = 0xFB7185;
static uint32_t   s_flash_col_bot = 0xE11D48;
static uint8_t    s_flash_phase   = 0;

/* 动画通知状态 */
static lv_obj_t        *s_nanim_img    = NULL;
static lv_image_dsc_t   s_nanim_dsc;
static const uint16_t  *s_nanim_frames = NULL;
static uint16_t         s_nanim_delays[16];
static int              s_nanim_cnt    = 0;
static int              s_nanim_idx    = 0;
static uint32_t         s_nanim_acc    = 0;
static uint32_t         s_nanim_group_ms = 0;
static char             s_nanim_group[16] = {0};

static lv_obj_t *s_rings[12];
static int       s_tile_cnt = 0;
static int       s_focus = 0;

static uint16_t *s_shadow_fb = NULL;
static uint16_t *s_wall_buf = NULL;
static lv_image_dsc_t s_wall_dsc;
static lv_obj_t *s_wall_img = NULL;

static ui_theme_t s_theme = UI_THEME_SKY_GLASS;
static bool       s_auto_rot = true;
static int        s_startup_mode = 0; /* 0=Overview, 1=Home, 2=Clock */
static int        s_pomo_preset = 0;  /* 0=25m, 1=45m, 2=5m */
static int        s_rot_deg = 0;
static int        s_cur_w = LCD_H_RES;
static int        s_cur_h = LCD_V_RES;
static bool       s_screen_off = false;
static bool       s_wake_by_notify = false;
static uint8_t    s_saved_bl = 75;

bool ui_is_landscape(void) { return s_cur_w > s_cur_h; }
int  ui_get_width(void)    { return s_cur_w; }
int  ui_get_height(void)   { return s_cur_h; }
int  ui_get_rotation(void) { return s_rot_deg; }
ui_theme_t ui_get_theme(void) { return s_theme; }
const lv_image_dsc_t *ui_get_wallpaper_dsc(void) { return s_wall_buf ? &s_wall_dsc : NULL; }

bool ui_get_auto_rotate(void) { return s_auto_rot; }
int  ui_get_startup_mode(void) { return s_startup_mode; }
int  ui_get_pomo_preset(void)  { return s_pomo_preset; }

const char *ui_theme_name(ui_theme_t theme)
{
    switch (theme) {
    case UI_THEME_SKY_GLASS:     return "天空玻璃";
    case UI_THEME_WARM_DAWN:     return "暖阳晨曦";
    case UI_THEME_GLACIER_FROST: return "冰川清霜";
    default:                     return "天空玻璃";
    }
}

const char *ui_startup_mode_name(int mode)
{
    switch (mode) {
    case 0:  return "综合";
    case 1:  return "主界面";
    case 2:  return "时钟";
    default: return "综合";
    }
}

void ui_set_auto_rotate(bool enable)
{
    s_auto_rot = enable;
    cfg_set_i32("ui", "auto_rot", enable ? 1 : 0);
    if (!enable) {
        cfg_set_i32("ui", "rot_deg", s_rot_deg);
    }
}

void ui_set_startup_mode(int mode)
{
    if (mode < 0 || mode > 2) mode = 0;
    s_startup_mode = mode;
    cfg_set_i32("ui", "startup", mode);
}

void ui_set_pomo_preset(int preset)
{
    if (preset < 0 || preset > 2) preset = 0;
    s_pomo_preset = preset;
    cfg_set_i32("ui", "pomo", preset);
}

void ui_set_brightness_persist(uint8_t percent)
{
    board_backlight_set(percent);
    cfg_set_i32("ui", "bl", (int32_t)board_backlight_get());
}

/* ------------------------------------------------------------ 弥散光壁纸 */
static void wallpaper_render(int w, int h, ui_theme_t theme)
{
    if (!s_wall_buf || w <= 0 || h <= 0) return;

    static const uint8_t kCorners[3][4][3] = {
        /* 0: Sky Glass */
        { {206, 232, 255}, {244, 240, 255}, {230, 224, 255}, {214, 238, 255} },
        /* 1: Warm Dawn */
        { {255, 251, 244}, {255, 226, 202}, {255, 242, 228}, {255, 210, 180} },
        /* 2: Glacier Frost */
        { {244, 248, 252}, {214, 245, 238}, {212, 244, 236}, {214, 232, 255} },
    };

    const uint8_t (*c)[3] = kCorners[(int)theme % 3];
    for (int y = 0; y < h; ++y) {
        int vy = (y * 256) / (h > 1 ? h - 1 : 1);
        int ivy = 256 - vy;
        uint16_t *row = s_wall_buf + (size_t)y * (size_t)w;
        for (int x = 0; x < w; ++x) {
            int vx = (x * 256) / (w > 1 ? w - 1 : 1);
            int ivx = 256 - vx;
            int w00 = ivx * ivy;
            int w10 = vx * ivy;
            int w01 = ivx * vy;
            int w11 = vx * vy;

            uint32_t r = (uint32_t)(c[0][0] * w00 + c[1][0] * w10 + c[2][0] * w01 + c[3][0] * w11) >> 16;
            uint32_t g = (uint32_t)(c[0][1] * w00 + c[1][1] * w10 + c[2][1] * w01 + c[3][1] * w11) >> 16;
            uint32_t b = (uint32_t)(c[0][2] * w00 + c[1][2] * w10 + c[2][2] * w01 + c[3][2] * w11) >> 16;
            row[x] = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
        }
    }

    memset(&s_wall_dsc, 0, sizeof(s_wall_dsc));
    s_wall_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_wall_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_wall_dsc.header.w = (uint32_t)w;
    s_wall_dsc.header.h = (uint32_t)h;
    s_wall_dsc.header.stride = (uint32_t)w * 2;
    s_wall_dsc.data_size = (uint32_t)w * (uint32_t)h * 2;
    s_wall_dsc.data = (const uint8_t *)s_wall_buf;

    if (s_wall_img) {
        lv_image_set_src(s_wall_img, &s_wall_dsc);
        lv_obj_set_size(s_wall_img, w, h);
        lv_obj_align(s_wall_img, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_move_background(s_wall_img);
    }
}

/* ------------------------------------------------------------ 显示驱动 */
static bool on_color_trans_done(esp_lcd_panel_io_handle_t io,
                                esp_lcd_panel_io_event_data_t *ed, void *ctx)
{
    (void)io; (void)ed;
    lv_display_flush_ready((lv_display_t *)ctx);
    return false;
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    (void)disp;
    esp_lcd_panel_handle_t panel = board_lcd_panel();

    if (s_shadow_fb && area->x1 >= 0 && area->y1 >= 0 &&
        area->x2 < s_cur_w && area->y2 < s_cur_h) {
        int w = area->x2 - area->x1 + 1;
        const uint16_t *src = (const uint16_t *)px_map;
        for (int y = area->y1; y <= area->y2; ++y) {
            memcpy(s_shadow_fb + (size_t)y * (size_t)s_cur_w + area->x1,
                   src, (size_t)w * sizeof(uint16_t));
            src += w;
        }
    }

    uint32_t px_cnt = (uint32_t)lv_area_get_size(area);
    uint16_t *p = (uint16_t *)px_map;
    for (uint32_t i = 0; i < px_cnt; ++i) {
        uint16_t v = p[i];
        p[i] = (uint16_t)((v >> 8) | (v << 8));
    }

    esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1,
                              area->x2 + 1, area->y2 + 1, px_map);
}

static uint32_t tick_cb(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static esp_err_t display_port_init(void)
{
    esp_lcd_panel_io_handle_t io = board_lcd_io();
    esp_lcd_panel_handle_t panel = board_lcd_panel();
    if (!io || !panel) return ESP_ERR_INVALID_STATE;

    lv_init();
    lv_tick_set_cb(tick_cb);

    s_disp = lv_display_create(LCD_H_RES, LCD_V_RES);
    lv_display_set_flush_cb(s_disp, flush_cb);

    const size_t max_w = (LCD_H_RES > LCD_V_RES) ? LCD_H_RES : LCD_V_RES;
    const size_t lines = 16;
    size_t buf_size = max_w * lines * sizeof(lv_color16_t);
    uint8_t *b1 = heap_caps_malloc(buf_size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    uint8_t *b2 = heap_caps_malloc(buf_size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!b1 || !b2) {
        if (b1) heap_caps_free(b1);
        if (b2) heap_caps_free(b2);
        b1 = heap_caps_malloc(buf_size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        b2 = NULL;
        if (!b1) return ESP_ERR_NO_MEM;
    }
    lv_display_set_buffers(s_disp, b1, b2, buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);

    esp_lcd_panel_io_callbacks_t cbs = { .on_color_trans_done = on_color_trans_done };
    esp_lcd_panel_io_register_event_callbacks(io, &cbs, s_disp);

    s_shadow_fb = heap_caps_calloc((size_t)LCD_H_RES * LCD_V_RES, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    if (s_shadow_fb) desk_link_register_fb(s_shadow_fb, LCD_H_RES, LCD_V_RES);
    s_wall_buf = heap_caps_calloc((size_t)LCD_H_RES * LCD_V_RES, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    return ESP_OK;
}

static void style_init(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_text_color(scr, lv_color_hex(0x1C2430), 0);
    lv_obj_set_style_text_font(scr, &ui_font_cn_14, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
}

/* ------------------------------------------------------------ Home 极简顶栏 */
static void home_bar_create(void)
{
    s_home_bar = lv_obj_create(s_screen);
    lv_obj_set_size(s_home_bar, s_cur_w, HOME_BAR_H);
    lv_obj_align(s_home_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(s_home_bar, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(s_home_bar, LV_OPA_50, 0);
    lv_obj_set_style_border_width(s_home_bar, 0, 0);
    lv_obj_set_style_radius(s_home_bar, 0, 0);
    lv_obj_set_style_pad_hor(s_home_bar, 12, 0);
    lv_obj_set_style_pad_ver(s_home_bar, 0, 0);
    lv_obj_remove_flag(s_home_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_home_date = lv_label_create(s_home_bar);
    lv_label_set_text(s_home_date, "AIBOX");
    lv_obj_set_style_text_color(s_home_date, lv_color_hex(0x1C2430), 0);
    lv_obj_align(s_home_date, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *rbox = lv_obj_create(s_home_bar);
    lv_obj_set_size(rbox, LV_SIZE_CONTENT, 18);
    lv_obj_set_style_bg_opa(rbox, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(rbox, 0, 0);
    lv_obj_set_style_pad_all(rbox, 0, 0);
    lv_obj_set_flex_flow(rbox, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rbox, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(rbox, 5, 0);
    lv_obj_align(rbox, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_remove_flag(rbox, LV_OBJ_FLAG_SCROLLABLE);

    s_home_dot = lv_obj_create(rbox);
    lv_obj_set_size(s_home_dot, 7, 7);
    lv_obj_set_style_bg_color(s_home_dot, lv_color_hex(0x34C759), 0);
    lv_obj_set_style_bg_opa(s_home_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_home_dot, 0, 0);
    lv_obj_set_style_radius(s_home_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(s_home_dot, LV_OBJ_FLAG_SCROLLABLE);

    s_home_bat = lv_label_create(rbox);
    lv_label_set_text(s_home_bat, "100%");
    lv_obj_set_style_text_color(s_home_bat, lv_color_hex(0x1C2430), 0);
}

static void home_bar_update(void)
{
    bool in_app = app_runtime_in_app();
    if (s_home_bar) {
        if (in_app) lv_obj_add_flag(s_home_bar, LV_OBJ_FLAG_HIDDEN);
        else        lv_obj_remove_flag(s_home_bar, LV_OBJ_FLAG_HIDDEN);
    }
    if (in_app) return;

    char buf[32];
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    if (lt.tm_year + 1900 >= 2024) {
        static const char *kW[7] = {"周日","周一","周二","周三","周四","周五","周六"};
        snprintf(buf, sizeof(buf), "%d月%d日 %s  %02d:%02d",
                 lt.tm_mon + 1, lt.tm_mday, kW[lt.tm_wday % 7], lt.tm_hour, lt.tm_min);
        lv_label_set_text(s_home_date, buf);
    }
    if (s_home_dot) {
        lv_obj_set_style_bg_color(s_home_dot,
            lv_color_hex(desk_link_host_online() ? 0x34C759 : 0x94A3B8), 0);
    }
    snprintf(buf, sizeof(buf), "%d%%", board_battery_percent());
    if (s_home_bat) lv_label_set_text(s_home_bat, buf);
}

/* ------------------------------------------------------------ 安卓 6 图标 Home 桌面 */
typedef struct {
    const char *id;
    uint32_t c_top;
    uint32_t c_bot;
    const char *glyph;
} icon_style_t;

static const icon_style_t *find_icon_style(const char *id)
{
    static const icon_style_t kStyles[] = {
        { "overview", 0x38BDF8, 0x007AFF, NULL             },
        { "clock",    0x1E293B, 0x0F172A, NULL             },
        { "weather",  0x2B8BFF, 0x67C3FF, NULL             },
        { "monitor",  0x1E1B4B, 0x312E81, NULL             },
        { "timer",    0xFF9F0A, 0xFF5E3A, NULL             },
        { "pet",      0xF472B6, 0xA855F7, NULL             },
        { "vocab",    0x10B981, 0x059669, NULL             },
        { "settings", 0x94A3B8, 0x64748B, LV_SYMBOL_SETTINGS },
    };
    for (size_t i = 0; i < sizeof(kStyles) / sizeof(kStyles[0]); ++i) {
        if (id && strcmp(id, kStyles[i].id) == 0) return &kStyles[i];
    }
    return &kStyles[0];
}

static void draw_apple_app_icon(lv_obj_t *icon, const char *id, const icon_style_t *st)
{
    if (!id) return;

    if (strcmp(id, "overview") == 0) {
        /* Apple Bento Widget 网格图标 */
        lv_obj_t *tl = lv_obj_create(icon);
        lv_obj_set_size(tl, 18, 16);
        lv_obj_align(tl, LV_ALIGN_TOP_LEFT, 8, 9);
        lv_obj_set_style_bg_color(tl, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(tl, LV_OPA_90, 0);
        lv_obj_set_style_border_width(tl, 0, 0);
        lv_obj_set_style_radius(tl, 5, 0);
        lv_obj_remove_flag(tl, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *tr = lv_obj_create(icon);
        lv_obj_set_size(tr, 14, 16);
        lv_obj_align(tr, LV_ALIGN_TOP_RIGHT, -8, 9);
        lv_obj_set_style_bg_color(tr, lv_color_hex(0xE0F2FE), 0);
        lv_obj_set_style_bg_opa(tr, LV_OPA_80, 0);
        lv_obj_set_style_border_width(tr, 0, 0);
        lv_obj_set_style_radius(tr, 5, 0);
        lv_obj_remove_flag(tr, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *bot = lv_obj_create(icon);
        lv_obj_set_size(bot, 35, 13);
        lv_obj_align(bot, LV_ALIGN_BOTTOM_MID, 0, -9);
        lv_obj_set_style_bg_color(bot, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(bot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(bot, 0, 0);
        lv_obj_set_style_radius(bot, 5, 0);
        lv_obj_remove_flag(bot, LV_OBJ_FLAG_SCROLLABLE);
    } else if (strcmp(id, "clock") == 0) {
        /* 经典 iOS 白色表盘时钟图标 */
        lv_obj_t *dial = lv_obj_create(icon);
        lv_obj_set_size(dial, 38, 38);
        lv_obj_center(dial);
        lv_obj_set_style_bg_color(dial, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(dial, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(dial, 0, 0);
        lv_obj_set_style_radius(dial, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_all(dial, 0, 0);
        lv_obj_remove_flag(dial, LV_OBJ_FLAG_SCROLLABLE);

        /* 时针（竖直向上） */
        lv_obj_t *hh = lv_obj_create(dial);
        lv_obj_set_size(hh, 3, 12);
        lv_obj_align(hh, LV_ALIGN_CENTER, 0, -5);
        lv_obj_set_style_bg_color(hh, lv_color_hex(0x1C2430), 0);
        lv_obj_set_style_border_width(hh, 0, 0);
        lv_obj_set_style_radius(hh, 2, 0);
        lv_obj_remove_flag(hh, LV_OBJ_FLAG_SCROLLABLE);

        /* 分针（向右） */
        lv_obj_t *mh = lv_obj_create(dial);
        lv_obj_set_size(mh, 12, 3);
        lv_obj_align(mh, LV_ALIGN_CENTER, 5, 0);
        lv_obj_set_style_bg_color(mh, lv_color_hex(0x1C2430), 0);
        lv_obj_set_style_border_width(mh, 0, 0);
        lv_obj_set_style_radius(mh, 2, 0);
        lv_obj_remove_flag(mh, LV_OBJ_FLAG_SCROLLABLE);

        /* 橙红色表心点 */
        lv_obj_t *dot = lv_obj_create(dial);
        lv_obj_set_size(dot, 6, 6);
        lv_obj_center(dot);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xFF9500), 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    } else if (strcmp(id, "weather") == 0) {
        /* 经典 iOS 天气图标：金色太阳 + 蓬松白云 */
        lv_obj_t *sun = lv_obj_create(icon);
        lv_obj_set_size(sun, 20, 20);
        lv_obj_align(sun, LV_ALIGN_TOP_RIGHT, -8, 8);
        lv_obj_set_style_bg_color(sun, lv_color_hex(0xFFD60A), 0);
        lv_obj_set_style_bg_grad_color(sun, lv_color_hex(0xFF9F0A), 0);
        lv_obj_set_style_bg_grad_dir(sun, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_opa(sun, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(sun, 0, 0);
        lv_obj_set_style_radius(sun, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(sun, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *c1 = lv_obj_create(icon);
        lv_obj_set_size(c1, 18, 18);
        lv_obj_align(c1, LV_ALIGN_BOTTOM_LEFT, 10, -12);
        lv_obj_set_style_bg_color(c1, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(c1, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c1, 0, 0);
        lv_obj_set_style_radius(c1, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(c1, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *c2 = lv_obj_create(icon);
        lv_obj_set_size(c2, 15, 15);
        lv_obj_align(c2, LV_ALIGN_BOTTOM_RIGHT, -10, -12);
        lv_obj_set_style_bg_color(c2, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(c2, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c2, 0, 0);
        lv_obj_set_style_radius(c2, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(c2, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *base = lv_obj_create(icon);
        lv_obj_set_size(base, 30, 12);
        lv_obj_align(base, LV_ALIGN_BOTTOM_MID, 0, -9);
        lv_obj_set_style_bg_color(base, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(base, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(base, 0, 0);
        lv_obj_set_style_radius(base, 6, 0);
        lv_obj_remove_flag(base, LV_OBJ_FLAG_SCROLLABLE);
    } else if (strcmp(id, "monitor") == 0) {
        /* Apple Activity 双圆环图标 */
        lv_obj_t *a1 = lv_arc_create(icon);
        lv_obj_set_size(a1, 38, 38);
        lv_obj_center(a1);
        lv_arc_set_bg_angles(a1, 0, 360);
        lv_arc_set_rotation(a1, 270);
        lv_arc_set_range(a1, 0, 100);
        lv_arc_set_value(a1, 76);
        lv_obj_remove_style(a1, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(a1, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(a1, 5, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a1, 5, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a1, lv_color_hex(0x1E3A5F), LV_PART_MAIN);
        lv_obj_set_style_arc_color(a1, lv_color_hex(0x38BDF8), LV_PART_INDICATOR);

        lv_obj_t *a2 = lv_arc_create(icon);
        lv_obj_set_size(a2, 24, 24);
        lv_obj_center(a2);
        lv_arc_set_bg_angles(a2, 0, 360);
        lv_arc_set_rotation(a2, 270);
        lv_arc_set_range(a2, 0, 100);
        lv_arc_set_value(a2, 62);
        lv_obj_remove_style(a2, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(a2, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(a2, 4, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a2, 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a2, lv_color_hex(0x164E3F), LV_PART_MAIN);
        lv_obj_set_style_arc_color(a2, lv_color_hex(0x34D399), LV_PART_INDICATOR);
    } else if (strcmp(id, "timer") == 0) {
        /* Apple Timer 圆环计时图标 */
        lv_obj_t *a = lv_arc_create(icon);
        lv_obj_set_size(a, 34, 34);
        lv_obj_center(a);
        lv_arc_set_bg_angles(a, 0, 360);
        lv_arc_set_rotation(a, 270);
        lv_arc_set_range(a, 0, 100);
        lv_arc_set_value(a, 70);
        lv_obj_remove_style(a, NULL, LV_PART_KNOB);
        lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_arc_width(a, 4, LV_PART_MAIN);
        lv_obj_set_style_arc_width(a, 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(a, lv_color_hex(0xFFD0A6), LV_PART_MAIN);
        lv_obj_set_style_arc_color(a, lv_color_hex(0xFFFFFF), LV_PART_INDICATOR);

        lv_obj_t *dot = lv_obj_create(icon);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_center(dot);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    } else if (strcmp(id, "pet") == 0) {
        /* 可爱圆团子小宠图标：白色圆脸 + 两只圆眼 + 粉腮红 */
        lv_obj_t *face = lv_obj_create(icon);
        lv_obj_set_size(face, 32, 28);
        lv_obj_center(face);
        lv_obj_set_style_bg_color(face, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(face, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(face, 0, 0);
        lv_obj_set_style_radius(face, 14, 0);
        lv_obj_set_style_pad_all(face, 0, 0);
        lv_obj_remove_flag(face, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *e1 = lv_obj_create(face);
        lv_obj_set_size(e1, 5, 6);
        lv_obj_align(e1, LV_ALIGN_CENTER, -6, -1);
        lv_obj_set_style_bg_color(e1, lv_color_hex(0x1E293B), 0);
        lv_obj_set_style_border_width(e1, 0, 0);
        lv_obj_set_style_radius(e1, 3, 0);
        lv_obj_remove_flag(e1, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *e2 = lv_obj_create(face);
        lv_obj_set_size(e2, 5, 6);
        lv_obj_align(e2, LV_ALIGN_CENTER, 6, -1);
        lv_obj_set_style_bg_color(e2, lv_color_hex(0x1E293B), 0);
        lv_obj_set_style_border_width(e2, 0, 0);
        lv_obj_set_style_radius(e2, 3, 0);
        lv_obj_remove_flag(e2, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *m = lv_obj_create(face);
        lv_obj_set_size(m, 6, 3);
        lv_obj_align(m, LV_ALIGN_CENTER, 0, 6);
        lv_obj_set_style_bg_color(m, lv_color_hex(0xF472B6), 0);
        lv_obj_set_style_border_width(m, 0, 0);
        lv_obj_set_style_radius(m, 2, 0);
        lv_obj_remove_flag(m, LV_OBJ_FLAG_SCROLLABLE);
    } else if (strcmp(id, "vocab") == 0) {
        /* 英语单词卡片图标：白色闪卡 + 醒目 Aa */
        lv_obj_t *card = lv_obj_create(icon);
        lv_obj_set_size(card, 34, 30);
        lv_obj_center(card);
        lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_radius(card, 8, 0);
        lv_obj_set_style_pad_all(card, 0, 0);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *aa = lv_label_create(card);
        lv_label_set_text(aa, "Aa");
        lv_obj_set_style_text_font(aa, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(aa, lv_color_hex(0x059669), 0);
        lv_obj_center(aa);
    } else {
        lv_obj_t *gl = lv_label_create(icon);
        lv_label_set_text(gl, st->glyph ? st->glyph : LV_SYMBOL_SETTINGS);
        lv_obj_set_style_text_font(gl, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(gl, lv_color_hex(0xFFFFFF), 0);
        lv_obj_center(gl);
    }
}

static void tile_set_focus(int idx, bool on)
{
    if (idx < 0 || idx >= s_tile_cnt || !s_rings[idx]) return;
    lv_obj_set_style_border_width(s_rings[idx], on ? 2 : 0, 0);
    lv_obj_set_style_border_color(s_rings[idx], lv_color_hex(0x007AFF), 0);
    lv_obj_set_style_bg_color(s_rings[idx], lv_color_hex(0x007AFF), 0);
    lv_obj_set_style_bg_opa(s_rings[idx], on ? 22 : LV_OPA_TRANSP, 0);
}

static void launcher_build(void)
{
    if (s_launcher) lv_obj_del(s_launcher);
    s_launcher = lv_obj_create(s_screen);
    lv_obj_set_size(s_launcher, s_cur_w, s_cur_h - HOME_BAR_H);
    lv_obj_align(s_launcher, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(s_launcher, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_launcher, 0, 0);
    lv_obj_set_style_pad_all(s_launcher, 0, 0);
    lv_obj_remove_flag(s_launcher, LV_OBJ_FLAG_SCROLLABLE);

    bool land = ui_is_landscape();
    int cols = land ? 4 : 3;
    int rows = land ? 2 : 3;
    int cell_w = (s_cur_w - 16) / cols;
    int cell_h = (s_cur_h - HOME_BAR_H - 12) / rows;
    int icon_sz = land ? 46 : 48;
    int ring_sz = icon_sz + 10;

    s_tile_cnt = 0;
    int n = app_runtime_count();
    for (int i = 0; i < n && i < 12; ++i) {
        const app_desc_t *app = app_runtime_at(i);
        const icon_style_t *st = find_icon_style(app->id);

        int col = i % cols;
        int row = i / cols;

        lv_obj_t *cell = lv_obj_create(s_launcher);
        lv_obj_set_size(cell, cell_w, cell_h);
        lv_obj_set_pos(cell, 10 + col * cell_w, 6 + row * cell_h);
        lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(cell, 0, 0);
        lv_obj_set_style_pad_all(cell, 0, 0);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(cell, 4, 0);
        lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);

        /* 外层焦点环 */
        lv_obj_t *ring = lv_obj_create(cell);
        lv_obj_set_size(ring, ring_sz, ring_sz);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 0, 0);
        lv_obj_set_style_radius(ring, 17, 0);
        lv_obj_set_style_pad_all(ring, 0, 0);
        lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);

        /* 安卓/iOS 彩色渐变圆角 Squircle 图标 */
        lv_obj_t *icon = lv_obj_create(ring);
        lv_obj_set_size(icon, icon_sz, icon_sz);
        lv_obj_center(icon);
        lv_obj_set_style_bg_color(icon, lv_color_hex(st->c_top), 0);
        lv_obj_set_style_bg_grad_color(icon, lv_color_hex(st->c_bot), 0);
        lv_obj_set_style_bg_grad_dir(icon, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_opa(icon, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(icon, 0, 0);
        lv_obj_set_style_radius(icon, 14, 0);
        lv_obj_set_style_shadow_width(icon, 10, 0);
        lv_obj_set_style_shadow_ofs_y(icon, 3, 0);
        lv_obj_set_style_shadow_color(icon, lv_color_hex(st->c_bot), 0);
        lv_obj_set_style_shadow_opa(icon, 55, 0);
        lv_obj_set_style_pad_all(icon, 0, 0);
        lv_obj_remove_flag(icon, LV_OBJ_FLAG_SCROLLABLE);

        draw_apple_app_icon(icon, app->id, st);

        lv_obj_t *name = lv_label_create(cell);
        lv_label_set_text(name, app->name);
        lv_obj_set_style_text_font(name, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(0x1C2430), 0);

        s_rings[s_tile_cnt++] = ring;
    }

    if (s_focus >= s_tile_cnt) s_focus = 0;
    if (s_tile_cnt > 0) tile_set_focus(s_focus, true);
}

void ui_launcher_refresh(void)
{
    launcher_build();
}

/* ------------------------------------------------------------ 应用层 */
lv_obj_t *ui_app_layer(void)
{
    if (!s_app_layer) {
        s_app_layer = lv_obj_create(s_screen);
        lv_obj_set_size(s_app_layer, s_cur_w, s_cur_h);
        lv_obj_align(s_app_layer, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_set_style_bg_opa(s_app_layer, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_app_layer, 0, 0);
        lv_obj_set_style_pad_all(s_app_layer, 10, 0);
        lv_obj_add_flag(s_app_layer, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_app_layer, LV_OBJ_FLAG_SCROLLABLE);
    }
    return s_app_layer;
}

bool ui_launch_app(int idx)
{
    if (idx < 0 || idx >= app_runtime_count()) return false;
    lv_obj_t *layer = ui_app_layer();
    if (app_runtime_in_app()) {
        app_runtime_back();
    }
    lv_obj_clean(layer);
    lv_obj_set_size(layer, s_cur_w, s_cur_h);
    lv_obj_align(layer, LV_ALIGN_TOP_LEFT, 0, 0);
    if (!app_runtime_launch(idx, layer)) return false;

    s_focus = idx;
    lv_obj_remove_flag(layer, LV_OBJ_FLAG_HIDDEN);
    if (s_launcher) lv_obj_add_flag(s_launcher, LV_OBJ_FLAG_HIDDEN);
    home_bar_update();
    return true;
}

bool ui_launch_app_by_id(const char *id)
{
    if (!id) return false;
    if (strcmp(id, "home") == 0 || strcmp(id, "launcher") == 0) {
        ui_go_home();
        return true;
    }
    for (int i = 0; i < app_runtime_count(); ++i) {
        const app_desc_t *a = app_runtime_at(i);
        if (a && a->id && strcmp(a->id, id) == 0) {
            return ui_launch_app(i);
        }
    }
    return false;
}

void ui_switch_content_app(int delta)
{
    int cnt = app_runtime_count();
    int limit = (cnt < CONTENT_APP_CNT) ? cnt : CONTENT_APP_CNT;
    if (limit <= 1) return;

    int cur_idx = 0;
    const app_desc_t *cur = app_runtime_current();
    for (int i = 0; i < limit; ++i) {
        if (app_runtime_at(i) == cur) { cur_idx = i; break; }
    }
    int next = (cur_idx + delta + limit) % limit;
    ui_launch_app(next);
}

void ui_go_home(void)
{
    if (app_runtime_back()) {
        lv_obj_t *layer = ui_app_layer();
        lv_obj_clean(layer);
        lv_obj_add_flag(layer, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_launcher) {
        lv_obj_remove_flag(s_launcher, LV_OBJ_FLAG_HIDDEN);
        for (int i = 0; i < s_tile_cnt; ++i) tile_set_focus(i, i == s_focus);
    }
    desk_link_send_view("home");
    home_bar_update();
}

static void toast_hide_cb(lv_timer_t *t)
{
    (void)t;
    if (s_toast) { lv_obj_del(s_toast); s_toast = NULL; }
    if (s_toast_tmr) { lv_timer_delete(s_toast_tmr); s_toast_tmr = NULL; }
}

void ui_toast(const char *msg)
{
    if (s_toast) { lv_obj_del(s_toast); s_toast = NULL; }
    if (s_toast_tmr) { lv_timer_delete(s_toast_tmr); s_toast_tmr = NULL; }
    s_toast = lv_label_create(lv_screen_active());
    lv_label_set_text(s_toast, msg);
    lv_obj_set_style_bg_color(s_toast, lv_color_hex(0x1C2430), 0);
    lv_obj_set_style_text_color(s_toast, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_90, 0);
    lv_obj_set_style_pad_hor(s_toast, 12, 0);
    lv_obj_set_style_pad_ver(s_toast, 6, 0);
    lv_obj_set_style_radius(s_toast, 14, 0);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -10);
    s_toast_tmr = lv_timer_create(toast_hide_cb, 1500, NULL);
}

static void health_modal_close(bool send_ack)
{
    if (s_modal_fx_tmr) {
        lv_timer_delete(s_modal_fx_tmr);
        s_modal_fx_tmr = NULL;
    }
    s_flash_card = NULL;
    s_flash_ttl  = NULL;
    s_flash_sub  = NULL;
    s_nanim_img  = NULL;
    s_nanim_frames = NULL;
    s_nanim_cnt  = 0;
    s_nanim_group[0] = '\0';
    s_nanim_group_ms = 0;
    pet_notify_anim_end();

    if (s_health_tmr) {
        lv_timer_delete(s_health_tmr);
        s_health_tmr = NULL;
    }
    if (s_health_modal) {
        lv_obj_del(s_health_modal);
        s_health_modal = NULL;
    }
    if (send_ack) {
        desk_link_send_health_ack(s_health_kind);
    }
    s_health_kind[0] = '\0';
}

static void health_modal_timeout_cb(lv_timer_t *t)
{
    (void)t;
    health_modal_close(false);
}

static void ui_show_health_alert(const char *kind, int mins, int dur_sec)
{
    health_modal_close(false);

    bool is_offwork = (kind && strcmp(kind, "offwork") == 0);
    bool is_water   = (kind && strcmp(kind, "water") == 0);
    strncpy(s_health_kind, (kind && kind[0]) ? kind : "sit", sizeof(s_health_kind) - 1);
    s_health_kind[sizeof(s_health_kind) - 1] = '\0';

    bool land = ui_is_landscape();
    uint32_t c_top = is_offwork ? 0xFFB84D : (is_water ? 0x38BDF8 : 0x34D399);
    uint32_t c_bot = is_offwork ? 0xFF5E3A : (is_water ? 0x0284C7 : 0x059669);
    uint32_t c_sub = is_offwork ? 0xEA580C : (is_water ? 0x0284C7 : 0x059669);
    const char *glyph = is_offwork ? LV_SYMBOL_BELL : (is_water ? LV_SYMBOL_TINT : LV_SYMBOL_REFRESH);
    const char *title = is_offwork ? "快下班啦" : (is_water ? "该喝口水啦" : "该起身活动啦");
    const char *tip   = is_offwork ? "记得提交代码 · 整理今日工作"
                      : (is_water  ? "补充水分 · 润润嗓子 · 放松一下"
                                   : "伸个懒腰 · 远眺 20 秒 · 保护眼睛");

    /* 半透明暗色遮罩 */
    s_health_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(s_health_modal, s_cur_w, s_cur_h);
    lv_obj_align(s_health_modal, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(s_health_modal, 95, 0);
    lv_obj_set_style_border_width(s_health_modal, 0, 0);
    lv_obj_set_style_radius(s_health_modal, 0, 0);
    lv_obj_set_style_pad_all(s_health_modal, 0, 0);
    lv_obj_remove_flag(s_health_modal, LV_OBJ_FLAG_SCROLLABLE);

    /* Apple 纯净白弹窗主卡（不透底字，保证清晰高级感） */
    lv_obj_t *card = lv_obj_create(s_health_modal);
    lv_obj_set_size(card, land ? 268 : 212, land ? 186 : 214);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_set_style_shadow_width(card, 22, 0);
    lv_obj_set_style_shadow_ofs_y(card, 8, 0);
    lv_obj_set_style_shadow_color(card, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_shadow_opa(card, 65, 0);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    /* 顶部彩色渐变圆徽 */
    lv_obj_t *badge = lv_obj_create(card);
    lv_obj_set_size(badge, 46, 46);
    lv_obj_set_style_bg_color(badge, lv_color_hex(c_top), 0);
    lv_obj_set_style_bg_grad_color(badge, lv_color_hex(c_bot), 0);
    lv_obj_set_style_bg_grad_dir(badge, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(badge, 0, 0);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(badge, 12, 0);
    lv_obj_set_style_shadow_ofs_y(badge, 3, 0);
    lv_obj_set_style_shadow_color(badge, lv_color_hex(c_bot), 0);
    lv_obj_set_style_shadow_opa(badge, 80, 0);
    lv_obj_set_style_pad_all(badge, 0, 0);
    lv_obj_remove_flag(badge, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ic = lv_label_create(badge);
    lv_label_set_text(ic, glyph);
    lv_obj_set_style_text_font(ic, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(ic, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(ic);

    /* 主标题 */
    lv_obj_t *ttl = lv_label_create(card);
    lv_label_set_text(ttl, title);
    lv_obj_set_style_text_font(ttl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(ttl, lv_color_hex(0x1C2430), 0);

    /* 时长 + 行动建议 */
    char buf[64];
    if (is_offwork) {
        snprintf(buf, sizeof(buf), "距离下班还有 %d 分钟", mins > 0 ? mins : 10);
    } else {
        snprintf(buf, sizeof(buf), "已连续工作 %d 分钟", mins > 0 ? mins : (is_water ? 30 : 45));
    }
    lv_obj_t *sub1 = lv_label_create(card);
    lv_label_set_text(sub1, buf);
    lv_obj_set_style_text_font(sub1, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(sub1, lv_color_hex(c_sub), 0);

    lv_obj_t *sub2 = lv_label_create(card);
    lv_label_set_text(sub2, tip);
    lv_obj_set_style_text_font(sub2, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(sub2, lv_color_hex(0x5A667A), 0);

    /* 底部确认胶囊 */
    lv_obj_t *btn = lv_obj_create(card);
    lv_obj_set_size(btn, 146, 28);
    lv_obj_set_style_bg_color(btn, lv_color_hex(c_top), 0);
    lv_obj_set_style_bg_grad_color(btn, lv_color_hex(c_bot), 0);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, "按任意键知道了");
    lv_obj_set_style_text_font(bl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(bl);

    if (dur_sec >= 0) {
        uint32_t hms = (dur_sec > 0) ? (uint32_t)dur_sec * 1000 : 30000;
        s_health_tmr = lv_timer_create(health_modal_timeout_cb, hms, NULL);
    }
}

static void ai_pill_hide(void)
{
    if (s_ai_pill_tmr) {
        lv_timer_delete(s_ai_pill_tmr);
        s_ai_pill_tmr = NULL;
    }
    if (s_ai_pill) {
        lv_obj_del(s_ai_pill);
        s_ai_pill = NULL;
    }
}

static void ai_pill_timeout_cb(lv_timer_t *t)
{
    (void)t;
    ai_pill_hide();
}

static void notify_flash_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_health_modal || !s_flash_card) return;
    s_flash_phase ^= 1;
    if (s_flash_phase) {
        /* 高亮反色脉冲：全屏高饱和边框 + 彩色高亮卡，余光极强 */
        lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(s_flash_col_bot), 0);
        lv_obj_set_style_bg_opa(s_health_modal, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_health_modal, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_color(s_flash_card, lv_color_hex(s_flash_col_top), 0);
        lv_obj_set_style_border_color(s_flash_card, lv_color_hex(0xFFFFFF), 0);
        if (s_flash_ttl) lv_obj_set_style_text_color(s_flash_ttl, lv_color_hex(0xFFFFFF), 0);
        if (s_flash_sub) lv_obj_set_style_text_color(s_flash_sub, lv_color_hex(0xFFF7ED), 0);
    } else {
        /* 清晰白卡脉冲：彩框白底深字，一眼可读文字 */
        lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(0x0F172A), 0);
        lv_obj_set_style_bg_opa(s_health_modal, 210, 0);
        lv_obj_set_style_border_color(s_health_modal, lv_color_hex(s_flash_col_top), 0);
        lv_obj_set_style_bg_color(s_flash_card, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_color(s_flash_card, lv_color_hex(s_flash_col_bot), 0);
        if (s_flash_ttl) lv_obj_set_style_text_color(s_flash_ttl, lv_color_hex(0x1C2430), 0);
        if (s_flash_sub) lv_obj_set_style_text_color(s_flash_sub, lv_color_hex(s_flash_col_bot), 0);
    }
}

static void notify_anim_show_frame(int fidx)
{
    if (!s_nanim_img || !s_nanim_frames || fidx < 0 || fidx >= s_nanim_cnt) return;
    memset(&s_nanim_dsc, 0, sizeof(s_nanim_dsc));
    s_nanim_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_nanim_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_nanim_dsc.header.w = PET_SPRITE_W;
    s_nanim_dsc.header.h = PET_SPRITE_H;
    s_nanim_dsc.header.stride = PET_SPRITE_W * 2;
    s_nanim_dsc.data_size = PET_SPRITE_BYTES;
    s_nanim_dsc.data = (const uint8_t *)(s_nanim_frames + (size_t)fidx * (PET_SPRITE_W * PET_SPRITE_H));
    lv_image_set_src(s_nanim_img, &s_nanim_dsc);
    lv_obj_invalidate(s_nanim_img);
}

static void notify_anim_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_nanim_img) return;
    if (s_nanim_group[0]) {
        s_nanim_group_ms += 50;
        if (s_nanim_group_ms >= 6000) {
            s_nanim_group_ms = 0;
            int slot = pet_resolve_notify_slot(s_nanim_group);
            if (slot >= 0) {
                /* 动画共用缓冲区，重载前解除图片引用，避免引用已释放的数据 */
                lv_image_set_src(s_nanim_img, NULL);
                s_nanim_frames = NULL;
                s_nanim_cnt = 0;
                if (pet_load_notify_anim(slot, &s_nanim_frames, s_nanim_delays, &s_nanim_cnt)) {
                    s_nanim_idx = 0;
                    s_nanim_acc = 0;
                    notify_anim_show_frame(0);
                }
            }
        }
    }
    if (s_nanim_cnt <= 1) return;
    s_nanim_acc += 50;
    if (s_nanim_acc >= s_nanim_delays[s_nanim_idx]) {
        s_nanim_acc = 0;
        s_nanim_idx = (s_nanim_idx + 1) % s_nanim_cnt;
        notify_anim_show_frame(s_nanim_idx);
    }
}

static void resolve_notify_colors(const desk_ai_event_t *ev, uint32_t *c_top, uint32_t *c_bot, uint32_t *c_sub)
{
    if (strcmp(ev->color, "red") == 0) {
        *c_top = 0xFB7185; *c_bot = 0xE11D48; *c_sub = 0xE11D48; return;
    }
    if (strcmp(ev->color, "orange") == 0) {
        *c_top = 0xFFB84D; *c_bot = 0xF97316; *c_sub = 0xEA580C; return;
    }
    if (strcmp(ev->color, "blue") == 0) {
        *c_top = 0x60A5FA; *c_bot = 0x2563EB; *c_sub = 0x2563EB; return;
    }
    if (strcmp(ev->color, "green") == 0) {
        *c_top = 0x34D399; *c_bot = 0x059669; *c_sub = 0x059669; return;
    }
    if (strcmp(ev->color, "purple") == 0) {
        *c_top = 0xC084FC; *c_bot = 0x7C3AED; *c_sub = 0x7C3AED; return;
    }
    if (strcmp(ev->color, "pink") == 0) {
        *c_top = 0xF472B6; *c_bot = 0xEC4899; *c_sub = 0xDB2777; return;
    }
    bool is_need = (strcmp(ev->state, "need_ok") == 0);
    bool is_err  = (strcmp(ev->state, "error") == 0);
    *c_top = is_err ? 0xFB7185 : (is_need ? 0xFFB84D : 0x34D399);
    *c_bot = is_err ? 0xE11D48 : (is_need ? 0xF97316 : 0x059669);
    *c_sub = is_err ? 0xE11D48 : (is_need ? 0xEA580C : 0x059669);
}

static void ui_show_ai_event(const desk_ai_event_t *ev)
{
    if (!ev) return;

    if (strcmp(ev->state, "idle") == 0) {
        ai_pill_hide();
        health_modal_close(false);
        return;
    }

    /* working：顶部灵动岛胶囊，不遮挡主时钟/监控 */
    if (strcmp(ev->state, "working") == 0) {
        ai_pill_hide();
        uint32_t p_a = 0x4F46E5, p_b = 0x2563EB, p_sh = 0x1E3A8A;
        if (ev->color[0]) {
            uint32_t ct, cb, cs;
            resolve_notify_colors(ev, &ct, &cb, &cs);
            p_a = cb; p_b = ct; p_sh = cs;
        }
        s_ai_pill = lv_obj_create(lv_screen_active());
        lv_obj_set_size(s_ai_pill, LV_SIZE_CONTENT, 28);
        lv_obj_align(s_ai_pill, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_set_style_bg_color(s_ai_pill, lv_color_hex(p_a), 0);
        lv_obj_set_style_bg_grad_color(s_ai_pill, lv_color_hex(p_b), 0);
        lv_obj_set_style_bg_grad_dir(s_ai_pill, LV_GRAD_DIR_HOR, 0);
        lv_obj_set_style_bg_opa(s_ai_pill, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_ai_pill, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(s_ai_pill, 1, 0);
        lv_obj_set_style_border_opa(s_ai_pill, 120, 0);
        lv_obj_set_style_radius(s_ai_pill, 14, 0);
        lv_obj_set_style_shadow_width(s_ai_pill, 12, 0);
        lv_obj_set_style_shadow_ofs_y(s_ai_pill, 3, 0);
        lv_obj_set_style_shadow_color(s_ai_pill,         lv_color_hex(p_sh), 0);
        lv_obj_set_style_shadow_opa(s_ai_pill, 70, 0);
        lv_obj_set_style_pad_hor(s_ai_pill, 12, 0);
        lv_obj_set_style_pad_ver(s_ai_pill, 0, 0);
        lv_obj_set_flex_flow(s_ai_pill, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(s_ai_pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(s_ai_pill, 6, 0);
        lv_obj_remove_flag(s_ai_pill, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *dot = lv_obj_create(s_ai_pill);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0x38BDF8), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(dot, 0, 0);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);

        char txt[64];
        if (ev->sub[0]) snprintf(txt, sizeof(txt), "%s 工作中 · %.18s", ev->app, ev->sub);
        else            snprintf(txt, sizeof(txt), "%s 正在执行中...", ev->app);
        lv_obj_t *lbl = lv_label_create(s_ai_pill);
        lv_label_set_text(lbl, txt);
        lv_obj_set_style_text_font(lbl, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), 0);

        s_ai_pill_tmr = lv_timer_create(ai_pill_timeout_cb, 45000, NULL);
        return;
    }

    /* 三大类联动通知：card(文字弹窗) | flash(闪烁通知) | anim(启动动画通知) */
    ai_pill_hide();
    health_modal_close(false);
    s_health_kind[0] = '\0'; /* 非健康计时类，确认不重置喝水/久坐计时 */

    bool is_need = (strcmp(ev->state, "need_ok") == 0);
    bool is_err  = (strcmp(ev->state, "error") == 0);
    bool land = ui_is_landscape();

    uint32_t c_top = 0, c_bot = 0, c_sub = 0;
    resolve_notify_colors(ev, &c_top, &c_bot, &c_sub);
    const char *glyph = is_err ? LV_SYMBOL_WARNING : (is_need ? LV_SYMBOL_BELL : LV_SYMBOL_OK);

    char title_buf[64];
    if (ev->title[0]) {
        snprintf(title_buf, sizeof(title_buf), "%s", ev->title);
    } else if (is_need) {
        snprintf(title_buf, sizeof(title_buf), "%s 等你确认", ev->app);
    } else if (is_err) {
        snprintf(title_buf, sizeof(title_buf), "%s 执行出错", ev->app);
    } else {
        snprintf(title_buf, sizeof(title_buf), "%s 任务完成", ev->app);
    }

    const char *sub_txt = ev->sub[0] ? ev->sub
                        : (is_need ? "请回到电脑审批或回复"
                         : (is_err ? "请回到电脑检查报错信息"
                                   : "可以回来查看运行结果啦"));

    /* ---------- 大类 2：闪烁通知（style="flash"） ---------- */
    if (strcmp(ev->style, "flash") == 0) {
        s_flash_col_top = c_top;
        s_flash_col_bot = c_bot;
        s_flash_phase   = 0;

        s_health_modal = lv_obj_create(lv_screen_active());
        lv_obj_set_size(s_health_modal, s_cur_w, s_cur_h);
        lv_obj_align(s_health_modal, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(c_bot), 0);
        lv_obj_set_style_bg_opa(s_health_modal, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_health_modal, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(s_health_modal, 10, 0);
        lv_obj_set_style_radius(s_health_modal, 0, 0);
        lv_obj_set_style_pad_all(s_health_modal, 0, 0);
        lv_obj_remove_flag(s_health_modal, LV_OBJ_FLAG_SCROLLABLE);

        s_flash_card = lv_obj_create(s_health_modal);
        lv_obj_set_size(s_flash_card, land ? 268 : 208, land ? 168 : 196);
        lv_obj_center(s_flash_card);
        lv_obj_set_style_bg_color(s_flash_card, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(s_flash_card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(s_flash_card, lv_color_hex(c_bot), 0);
        lv_obj_set_style_border_width(s_flash_card, 4, 0);
        lv_obj_set_style_radius(s_flash_card, 24, 0);
        lv_obj_set_style_pad_all(s_flash_card, 14, 0);
        lv_obj_set_flex_flow(s_flash_card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(s_flash_card, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(s_flash_card, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *badge = lv_obj_create(s_flash_card);
        lv_obj_set_size(badge, 44, 44);
        lv_obj_set_style_bg_color(badge, lv_color_hex(c_bot), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(badge, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(badge, 2, 0);
        lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_all(badge, 0, 0);
        lv_obj_remove_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *ic = lv_label_create(badge);
        lv_label_set_text(ic, LV_SYMBOL_BELL);
        lv_obj_set_style_text_font(ic, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(ic, lv_color_hex(0xFFFFFF), 0);
        lv_obj_center(ic);

        s_flash_ttl = lv_label_create(s_flash_card);
        lv_label_set_text(s_flash_ttl, title_buf);
        lv_obj_set_style_text_font(s_flash_ttl, &ui_font_cn_16, 0);
        lv_obj_set_style_text_color(s_flash_ttl, lv_color_hex(0x1C2430), 0);

        s_flash_sub = lv_label_create(s_flash_card);
        lv_label_set_text(s_flash_sub, sub_txt);
        lv_obj_set_style_text_font(s_flash_sub, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(s_flash_sub, lv_color_hex(c_sub), 0);

        if (ev->sticky) {
            lv_obj_t *hint = lv_label_create(s_flash_card);
            lv_label_set_text(hint, "按任意键手动取消");
            lv_obj_set_style_text_font(hint, &ui_font_cn_14, 0);
            lv_obj_set_style_text_color(hint, lv_color_hex(0x64748B), 0);
        }

        s_modal_fx_tmr = lv_timer_create(notify_flash_cb, 260, NULL);
        if (!ev->sticky) {
            uint32_t ms = (ev->dur > 0) ? (uint32_t)ev->dur * 1000 : 30000;
            s_health_tmr = lv_timer_create(health_modal_timeout_cb, ms, NULL);
        }
        return;
    }

    /* ---------- 大类 3：启动动画通知（style="anim"） ---------- */
    if (strcmp(ev->style, "anim") == 0) {
        const char *anim = ev->anim;
        if (strlen(anim) > 3 && anim[0] >= '0' && anim[0] <= '9' &&
            anim[1] >= '0' && anim[1] <= '9' && anim[2] == '_') anim += 3;
        int slot = anim[0] ? pet_resolve_notify_slot(anim) : -1;
        if (slot < 0) {
            anim = strcmp(ev->state, "error") == 0 ? "alert" :
                   strcmp(ev->state, "need_ok") == 0 ? "confirm" : "success";
            slot = pet_resolve_notify_slot(anim);
        }
        if (slot >= 0 && pet_load_notify_anim(slot, &s_nanim_frames, s_nanim_delays, &s_nanim_cnt)) {
            s_nanim_idx = 0;
            s_nanim_acc = 0;
            s_nanim_group_ms = 0;
            if (!strchr(anim, '_')) {
                snprintf(s_nanim_group, sizeof(s_nanim_group), "%s", anim);
            }

            s_health_modal = lv_obj_create(lv_screen_active());
            lv_obj_set_size(s_health_modal, s_cur_w, s_cur_h);
            lv_obj_align(s_health_modal, LV_ALIGN_TOP_LEFT, 0, 0);
            lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(0xFFFFFF), 0);
            lv_obj_set_style_bg_opa(s_health_modal, LV_OPA_COVER, 0);
            lv_obj_set_style_border_color(s_health_modal, lv_color_hex(c_top), 0);
            lv_obj_set_style_border_width(s_health_modal, 5, 0);
            lv_obj_set_style_radius(s_health_modal, 0, 0);
            lv_obj_set_style_pad_all(s_health_modal, 0, 0);
            lv_obj_remove_flag(s_health_modal, LV_OBJ_FLAG_SCROLLABLE);

            s_nanim_img = lv_image_create(s_health_modal);
            lv_obj_align(s_nanim_img, LV_ALIGN_TOP_MID, 0, land ? 2 : 48);
            notify_anim_show_frame(0);

            /* 底部通知气泡条 */
            lv_obj_t *pill = lv_obj_create(s_health_modal);
            lv_obj_set_size(pill, LV_SIZE_CONTENT, 28);
            lv_obj_align(pill, LV_ALIGN_BOTTOM_MID, 0, -5);
            lv_obj_set_style_bg_color(pill, lv_color_hex(c_bot), 0);
            lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(pill, 0, 0);
            lv_obj_set_style_radius(pill, 16, 0);
            lv_obj_set_style_pad_hor(pill, 14, 0);
            lv_obj_set_style_pad_ver(pill, 0, 0);
            lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);

            lv_obj_t *lbl = lv_label_create(pill);
            lv_label_set_text(lbl, title_buf);
            lv_obj_set_style_text_font(lbl, &ui_font_cn_14, 0);
            lv_obj_set_style_text_color(lbl, lv_color_hex(0xFFFFFF), 0);

            s_modal_fx_tmr = lv_timer_create(notify_anim_cb, 50, NULL);
            if (!ev->sticky) {
                uint32_t ms = (ev->dur > 0) ? (uint32_t)ev->dur * 1000 : 30000;
                s_health_tmr = lv_timer_create(health_modal_timeout_cb, ms, NULL);
            }
            return;
        }
        /* 若无动画可用则自动优雅降级为文字弹窗 */
    }

    /* ---------- 大类 1：文字弹窗（style="card"，默认） ---------- */

    s_health_modal = lv_obj_create(lv_screen_active());
    lv_obj_set_size(s_health_modal, s_cur_w, s_cur_h);
    lv_obj_align(s_health_modal, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(s_health_modal, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(s_health_modal, 95, 0);
    lv_obj_set_style_border_width(s_health_modal, 0, 0);
    lv_obj_set_style_radius(s_health_modal, 0, 0);
    lv_obj_set_style_pad_all(s_health_modal, 0, 0);
    lv_obj_remove_flag(s_health_modal, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *card = lv_obj_create(s_health_modal);
    lv_obj_set_size(card, land ? 268 : 212, land ? 186 : 214);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_set_style_shadow_width(card, 22, 0);
    lv_obj_set_style_shadow_ofs_y(card, 8, 0);
    lv_obj_set_style_shadow_color(card, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_shadow_opa(card, 65, 0);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *badge = lv_obj_create(card);
    lv_obj_set_size(badge, 46, 46);
    lv_obj_set_style_bg_color(badge, lv_color_hex(c_top), 0);
    lv_obj_set_style_bg_grad_color(badge, lv_color_hex(c_bot), 0);
    lv_obj_set_style_bg_grad_dir(badge, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(badge, 0, 0);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(badge, 12, 0);
    lv_obj_set_style_shadow_ofs_y(badge, 3, 0);
    lv_obj_set_style_shadow_color(badge, lv_color_hex(c_bot), 0);
    lv_obj_set_style_shadow_opa(badge, 80, 0);
    lv_obj_set_style_pad_all(badge, 0, 0);
    lv_obj_remove_flag(badge, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ic = lv_label_create(badge);
    lv_label_set_text(ic, glyph);
    lv_obj_set_style_text_font(ic, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(ic, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(ic);

    lv_obj_t *ttl = lv_label_create(card);
    lv_label_set_text(ttl, title_buf);
    lv_obj_set_style_text_font(ttl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(ttl, lv_color_hex(0x1C2430), 0);

    lv_obj_t *sub = lv_label_create(card);
    lv_label_set_text(sub, sub_txt);
    lv_obj_set_style_text_font(sub, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(sub, lv_color_hex(c_sub), 0);

    lv_obj_t *btn = lv_obj_create(card);
    lv_obj_set_size(btn, 146, 28);
    lv_obj_set_style_bg_color(btn, lv_color_hex(c_top), 0);
    lv_obj_set_style_bg_grad_color(btn, lv_color_hex(c_bot), 0);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *bl = lv_label_create(btn);
    lv_label_set_text(bl, ev->sticky ? "按任意键手动取消" : "按任意键知道了");
    lv_obj_set_style_text_font(bl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(bl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(bl);

    if (!ev->sticky) {
        uint32_t ms = (ev->dur > 0) ? (uint32_t)ev->dur * 1000 : 30000;
        s_health_tmr = lv_timer_create(health_modal_timeout_cb, ms, NULL);
    }
}

/* ------------------------------------------------------------ 按键分发 */
static void handle_key(uint8_t mask)
{
    desk_link_send_key(mask);

    /* 弹窗显示中：按任意键关闭弹窗（健康类同步回传 ack） */
    if (s_health_modal) {
        health_modal_close(s_health_kind[0] != '\0');
        return;
    }

    /* 独立物理返回键（XIO_KEY_Q）：从任意应用一键返回 Home 主界面 */
    if (mask & KEY_BACK) {
        if (app_runtime_in_app()) {
            ui_go_home();
        }
        return;
    }

    if (app_runtime_in_app()) {
        const app_desc_t *app = app_runtime_current();
        if (app && app->on_key && app->on_key(mask)) return;

        /* 内容应用未消费 L/R 键时：直接上/下切换上一个/下一个应用 */
        if (mask & KEY_RIGHT) {
            ui_switch_content_app(+1);
        } else if (mask & KEY_LEFT) {
            ui_switch_content_app(-1);
        }
        return;
    }

    /* Home 安卓图标桌面：L/R 移焦点，M 打开选中 App */
    if (s_tile_cnt == 0) return;
    if (mask & KEY_RIGHT) {
        tile_set_focus(s_focus, false);
        s_focus = (s_focus + 1) % s_tile_cnt;
        tile_set_focus(s_focus, true);
    } else if (mask & KEY_LEFT) {
        tile_set_focus(s_focus, false);
        s_focus = (s_focus + s_tile_cnt - 1) % s_tile_cnt;
        tile_set_focus(s_focus, true);
    } else if (mask & KEY_MIDDLE) {
        ui_launch_app(s_focus);
    }
}

/* ------------------------------------------------------------ 旋转 & 主题 */
void ui_set_rotation(int deg)
{
    if (deg != 0 && deg != 90 && deg != 180 && deg != 270) return;
    if (deg == s_rot_deg) return;

    esp_lcd_panel_handle_t panel = board_lcd_panel();
    if (!panel || !s_disp) return;

    bool swap_xy = (deg == 90 || deg == 270);
    bool mx = (deg == 90 || deg == 180);
    bool my = (deg == 180 || deg == 270);

    esp_lcd_panel_swap_xy(panel, swap_xy);
    esp_lcd_panel_mirror(panel, mx, my);

    s_rot_deg = deg;
    s_cur_w = swap_xy ? LCD_V_RES : LCD_H_RES;
    s_cur_h = swap_xy ? LCD_H_RES : LCD_V_RES;

    if (s_shadow_fb) {
        memset(s_shadow_fb, 0, (size_t)LCD_H_RES * LCD_V_RES * sizeof(uint16_t));
        desk_link_register_fb(s_shadow_fb, s_cur_w, s_cur_h);
    }

    lv_display_set_resolution(s_disp, s_cur_w, s_cur_h);
    wallpaper_render(s_cur_w, s_cur_h, s_theme);

    if (s_home_bar) {
        lv_obj_set_size(s_home_bar, s_cur_w, HOME_BAR_H);
        lv_obj_align(s_home_bar, LV_ALIGN_TOP_MID, 0, 0);
    }
    if (s_app_layer) {
        lv_obj_set_size(s_app_layer, s_cur_w, s_cur_h);
        lv_obj_align(s_app_layer, LV_ALIGN_TOP_LEFT, 0, 0);
    }

    int cur_idx = -1;
    if (app_runtime_in_app()) {
        const app_desc_t *cur = app_runtime_current();
        for (int i = 0; i < app_runtime_count(); ++i) {
            if (app_runtime_at(i) == cur) { cur_idx = i; break; }
        }
        app_runtime_back();
        if (s_app_layer) lv_obj_clean(s_app_layer);
    }

    launcher_build();
    if (cur_idx >= 0) {
        ui_launch_app(cur_idx);
    } else {
        home_bar_update();
    }

    /* 若当前正在显示通知弹窗（文字/闪烁/动画），同步自适应新横竖屏尺寸并置顶 */
    if (s_health_modal) {
        bool land = ui_is_landscape();
        lv_obj_set_size(s_health_modal, s_cur_w, s_cur_h);
        lv_obj_align(s_health_modal, LV_ALIGN_TOP_LEFT, 0, 0);
        if (s_nanim_img) {
            lv_obj_align(s_nanim_img, LV_ALIGN_TOP_MID, 0, land ? 2 : 48);
        } else if (s_flash_card) {
            lv_obj_set_size(s_flash_card, land ? 268 : 208, land ? 168 : 196);
            lv_obj_center(s_flash_card);
        } else if (lv_obj_get_child_count(s_health_modal) > 0) {
            lv_obj_t *card = lv_obj_get_child(s_health_modal, 0);
            if (card) {
                lv_obj_set_size(card, land ? 268 : 212, land ? 186 : 214);
                lv_obj_center(card);
            }
        }
        lv_obj_move_foreground(s_health_modal);
    }
    if (s_ai_pill) {
        lv_obj_align(s_ai_pill, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_move_foreground(s_ai_pill);
    }

    lv_obj_invalidate(lv_screen_active());
    ESP_LOGI(TAG, "rotated to %d deg (%dx%d)", deg, s_cur_w, s_cur_h);
}

void ui_set_theme(ui_theme_t theme)
{
    if ((int)theme < 0 || theme >= UI_THEME_COUNT) return;
    s_theme = theme;
    cfg_set_i32("ui", "theme", (int32_t)theme);
    wallpaper_render(s_cur_w, s_cur_h, s_theme);

    if (app_runtime_in_app()) {
        const app_desc_t *cur = app_runtime_current();
        for (int i = 0; i < app_runtime_count(); ++i) {
            if (app_runtime_at(i) == cur) {
                ui_launch_app(i);
                break;
            }
        }
    }
    lv_obj_invalidate(lv_screen_active());
    ESP_LOGI(TAG, "theme -> %s", ui_theme_name(theme));
}

static void imu_auto_rotate_poll(int64_t now_ms)
{
    static int64_t s_last_poll = 0;
    static int s_cand_deg = -1;
    static int s_cand_cnt = 0;

    if (!s_auto_rot || !board_imu_ready()) return;
    if (now_ms - s_last_poll < 250) return;
    s_last_poll = now_ms;

    int16_t ax = 0, ay = 0, az = 0;
    if (!board_imu_read_xyz(&ax, &ay, &az)) return;

    int abx = ax >= 0 ? ax : -ax;
    int aby = ay >= 0 ? ay : -ay;
    int target = -1;
    if (abx > 550 && abx > aby + 200) {
        target = (ax > 0) ? 0 : 180;
    } else if (aby > 550 && aby > abx + 200) {
        target = (ay > 0) ? 270 : 90;
    }
    if (target < 0 || target == s_rot_deg) {
        s_cand_deg = -1;
        s_cand_cnt = 0;
        return;
    }

    if (target == s_cand_deg) {
        if (++s_cand_cnt >= 3) {
            ui_set_rotation(target);
            s_cand_deg = -1;
            s_cand_cnt = 0;
        }
    } else {
        s_cand_deg = target;
        s_cand_cnt = 1;
    }
}

static void ui_set_screen_power(bool on)
{
    esp_lcd_panel_handle_t panel = board_lcd_panel();
    if (!on) {
        if (s_screen_off) return;
        health_modal_close(false);
        ai_pill_hide();
        uint8_t cur_bl = board_backlight_get();
        if (cur_bl >= 10) s_saved_bl = cur_bl;
        board_backlight_set(0);
        if (panel) esp_lcd_panel_disp_on_off(panel, false);
        s_screen_off = true;
        ESP_LOGI(TAG, "screen OFF (saved bl=%u)", s_saved_bl);
    } else {
        if (!s_screen_off) return;
        if (panel) esp_lcd_panel_disp_on_off(panel, true);
        board_backlight_set(s_saved_bl >= 10 ? s_saved_bl : 75);
        s_screen_off = false;
        lv_obj_invalidate(lv_screen_active());
        ESP_LOGI(TAG, "screen ON (restored bl=%u)", board_backlight_get());
    }
}

/* ------------------------------------------------------------ 任务 */
static void home_bar_timer_cb(lv_timer_t *t)
{
    (void)t;
    home_bar_update();
}

static void ui_task(void *arg)
{
    (void)arg;
    esp_err_t err = ui_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ui init failed 0x%x", err);
        vTaskDelete(NULL);
        return;
    }

    int64_t boot_ms = esp_timer_get_time() / 1000;

    while (1) {
        int scr_req = desk_link_take_screen_req();
        if (scr_req >= 0) {
            ui_set_screen_power(scr_req != 0);
            s_wake_by_notify = false;
        }

        if (s_screen_off) {
            uint8_t wake_keys = board_key_poll();
            if (wake_keys) {
                /* 息屏状态下按任意键临时唤醒并吞掉该次按键 */
                ui_set_screen_power(true);
                s_wake_by_notify = false;
            }
            /* 息屏时收到通知（健康提醒 / AI 弹窗）则自动亮屏并显示 */
            desk_health_alert_t off_ha;
            if (desk_link_take_health_alert(&off_ha)) {
                ui_set_screen_power(true);
                s_wake_by_notify = true;
                ui_show_health_alert(off_ha.kind, off_ha.mins, off_ha.dur);
                continue;
            }
            desk_ai_event_t off_ae;
            if (desk_link_take_ai_event(&off_ae)) {
                if (strcmp(off_ae.state, "idle") != 0 && strcmp(off_ae.state, "working") != 0) {
                    ui_set_screen_power(true);
                    s_wake_by_notify = true;
                    ui_show_ai_event(&off_ae);
                    continue;
                }
            }
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }

        lv_timer_handler();

        /* 因通知亮屏：通知结束后恢复主机要求的息屏状态 */
        if (s_wake_by_notify && !s_health_modal) {
            s_wake_by_notify = false;
            ui_set_screen_power(false);
            continue;
        }
        int64_t now_ms = esp_timer_get_time() / 1000;
        int rot_req = desk_link_take_rot_req();
        if (rot_req >= 0) {
            ui_set_rotation(rot_req);
        } else {
            imu_auto_rotate_poll(now_ms);
        }

        int theme_req = desk_link_take_theme_req();
        if (theme_req >= 0) {
            ui_set_theme((ui_theme_t)theme_req);
        }

        char open_id[24];
        if (desk_link_take_open_req(open_id, sizeof(open_id))) {
            ui_launch_app_by_id(open_id);
        }

        desk_health_alert_t ha;
        if (desk_link_take_health_alert(&ha)) {
            ui_show_health_alert(ha.kind, ha.mins, ha.dur);
        }

        desk_ai_event_t ae;
        if (desk_link_take_ai_event(&ae)) {
            ui_show_ai_event(&ae);
        }

        uint8_t keys = board_key_poll();
        if (now_ms - boot_ms < 800) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        if (keys) handle_key(keys);

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

esp_err_t ui_init(void)
{
    ESP_RETURN_ON_ERROR(display_port_init(), TAG, "display port");

    /* 恢复持久化设置 */
    int32_t saved_t = cfg_get_i32("ui", "theme", 0);
    if (saved_t >= 0 && saved_t < UI_THEME_COUNT) s_theme = (ui_theme_t)saved_t;
    s_auto_rot = cfg_get_i32("ui", "auto_rot", 1) != 0;
    s_startup_mode = (int)cfg_get_i32("ui", "startup", 0);
    s_pomo_preset = (int)cfg_get_i32("ui", "pomo", 0);
    int32_t saved_bl = cfg_get_i32("ui", "bl", 75);
    if (saved_bl >= 10 && saved_bl <= 100) board_backlight_set((uint8_t)saved_bl);

    s_screen = lv_screen_active();
    style_init();

    s_wall_img = lv_image_create(s_screen);
    wallpaper_render(s_cur_w, s_cur_h, s_theme);

    home_bar_create();
    launcher_build();
    ui_app_layer();

    lv_timer_create(home_bar_timer_cb, 1000, NULL);

    /* 若关闭自动旋转，恢复上次锁定角度 */
    if (!s_auto_rot) {
        int32_t saved_deg = cfg_get_i32("ui", "rot_deg", 270);
        if (saved_deg == 0 || saved_deg == 90 || saved_deg == 180 || saved_deg == 270) {
            ui_set_rotation((int)saved_deg);
        }
    }

    /* 开机默认打开 Overview 综合页（或按 Settings 设定的启动页） */
    if (s_startup_mode == 0) {
        ui_launch_app_by_id("overview");
    } else if (s_startup_mode == 2) {
        ui_launch_app_by_id("clock");
    } else {
        ui_go_home();
    }

    ESP_LOGI(TAG, "LVGL %d.%d ready, %d apps (startup=%s)",
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
             app_runtime_count(), ui_startup_mode_name(s_startup_mode));
    return ESP_OK;
}

esp_err_t ui_start_task(void)
{
    if (xTaskCreatePinnedToCore(ui_task, "ui", 8192, NULL, 5, NULL, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
