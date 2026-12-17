/*
 * Desk Companion v2.2 — Apple 现代浅色毛玻璃全中文 UI
 *
 * 6 大独立应用（支持横屏 320x240 / 竖屏 240x320，独立物理返回键 XIO_KEY_Q 一键回 Home）：
 *   0. 综合 (overview)  — Apple StandBy 风格：大时钟(含秒) + 简略天气图标 + 下班进度 + CPU/MEM 双环
 *   1. 时钟 (clock)     — Apple StandBy 纯大时钟：60px 超大数字 + 极小天气胶囊 + 下班进度条
 *   2. 天气 (weather)   — 仿 iOS 苹果天气：动态天空渐变背景 + 手绘天气插画 + 温度范围彩条 + 2x2 毛玻璃指标卡
 *   3. 监控 (monitor)   — 仿 macOS 活动监视器：CPU/MEM 双环 + 12 柱实时历史曲线 + 上下行网速卡
 *   4. 番茄钟 (timer)   — 仿 Apple Watch 计时器：发光圆弧 + 预设时长 + M 键启停
 *   5. 设置 (settings)  — 仿 iOS 分组设置：彩色圆角图标 + 中文项 + 绿色拨动开关 + NVS 持久化
 */
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ui.h"
#include "ui_apps.h"
#include "ui_font_cn.h"
#include "ui_pet_sprites.h"
#include "app_runtime.h"
#include "board.h"
#include "desk_link.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "wear_levelling.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "miniz.h"
#include <sys/stat.h>
#include <unistd.h>

/* ------------------------------------------------------------ Apple 调色板 */
#define COL_TEXT      0x1C2430
#define COL_TEXT_2    0x5A667A
#define COL_TEXT_3    0x8E9AAF
#define COL_BLUE      0x007AFF
#define COL_CYAN      0x32ADE6
#define COL_GREEN     0x34C759
#define COL_EMERALD   0x10B981
#define COL_ORANGE    0xFF9500
#define COL_CORAL     0xFF6B4A
#define COL_RED       0xFF3B30
#define COL_PURPLE    0x5856D6

/* ------------------------------------------------------------ 中文化映射工具 */
static const char *city_to_cn(const char *city)
{
    if (!city || !city[0]) return "上海";
    if (strcmp(city, "SH") == 0 || strcmp(city, "Shanghai") == 0)   return "上海";
    if (strcmp(city, "BJ") == 0 || strcmp(city, "Beijing") == 0)    return "北京";
    if (strcmp(city, "SZ") == 0 || strcmp(city, "Shenzhen") == 0)   return "深圳";
    if (strcmp(city, "GZ") == 0 || strcmp(city, "Guangzhou") == 0)  return "广州";
    if (strcmp(city, "HZ") == 0 || strcmp(city, "Hangzhou") == 0)   return "杭州";
    if (strcmp(city, "CD") == 0 || strcmp(city, "Chengdu") == 0)    return "成都";
    if (strcmp(city, "NJ") == 0 || strcmp(city, "Nanjing") == 0)    return "南京";
    if (strcmp(city, "WH") == 0 || strcmp(city, "Wuhan") == 0)      return "武汉";
    if (strcmp(city, "XA") == 0 || strcmp(city, "Xian") == 0)       return "西安";
    if (strcmp(city, "SUZ") == 0 || strcmp(city, "Suzhou") == 0)    return "苏州";
    return city;
}

static const char *cond_to_cn(const char *cond)
{
    if (!cond || !cond[0]) return "多云";
    if (strcmp(cond, "Sunny") == 0 || strcmp(cond, "Clear") == 0) return "晴朗";
    if (strcmp(cond, "Cloudy") == 0)  return "多云";
    if (strcmp(cond, "Fog") == 0)     return "薄雾";
    if (strcmp(cond, "Rain") == 0)    return "小雨";
    if (strcmp(cond, "Storm") == 0)   return "雷雨";
    if (strcmp(cond, "Snow") == 0)    return "降雪";
    return cond;
}

/* ------------------------------------------------------------ 通用毛玻璃组件 */
static lv_obj_t *glass_card(lv_obj_t *parent, lv_coord_t w, lv_coord_t h,
                            int radius, lv_opa_t opa)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_set_size(c, w, h);
    lv_obj_set_style_bg_color(c, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(c, opa, 0);
    lv_obj_set_style_border_color(c, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_set_style_border_opa(c, LV_OPA_90, 0);
    lv_obj_set_style_radius(c, radius, 0);
    lv_obj_set_style_shadow_width(c, 14, 0);
    lv_obj_set_style_shadow_ofs_y(c, 4, 0);
    lv_obj_set_style_shadow_color(c, lv_color_hex(0x64748B), 0);
    lv_obj_set_style_shadow_opa(c, 22, 0);
    lv_obj_set_style_pad_all(c, 10, 0);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    return c;
}

static lv_obj_t *make_pill(lv_obj_t *parent, lv_coord_t h, lv_opa_t opa)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_size(p, LV_SIZE_CONTENT, h);
    lv_obj_set_style_bg_color(p, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(p, opa, 0);
    lv_obj_set_style_border_color(p, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_border_opa(p, LV_OPA_80, 0);
    lv_obj_set_style_radius(p, h / 2, 0);
    lv_obj_set_style_pad_hor(p, 9, 0);
    lv_obj_set_style_pad_ver(p, 0, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(p, 5, 0);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

static lv_obj_t *color_dot(lv_obj_t *parent, int sz, uint32_t hex)
{
    lv_obj_t *d = lv_obj_create(parent);
    lv_obj_set_size(d, sz, sz);
    lv_obj_set_style_bg_color(d, lv_color_hex(hex), 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    return d;
}

/* 迷你天气矢量小图标（太阳/云/雨），用于综合页与时钟页胶囊 */
static void draw_mini_weather_icon(lv_obj_t *parent, const char *cond)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_size(box, 16, 14);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);

    bool sunny = cond && (strcmp(cond, "Sunny") == 0 || strcmp(cond, "Clear") == 0);
    bool rain  = cond && (strcmp(cond, "Rain") == 0 || strcmp(cond, "Storm") == 0);

    if (sunny) {
        lv_obj_t *s = color_dot(box, 10, 0xFFB800);
        lv_obj_center(s);
    } else {
        if (!rain) {
            lv_obj_t *s = color_dot(box, 7, 0xFFB800);
            lv_obj_align(s, LV_ALIGN_TOP_RIGHT, -1, 0);
        }
        lv_obj_t *c1 = color_dot(box, 8, rain ? 0x64748B : 0x94A3B8);
        lv_obj_align(c1, LV_ALIGN_BOTTOM_LEFT, 1, -2);
        lv_obj_t *c2 = color_dot(box, 7, rain ? 0x64748B : 0x94A3B8);
        lv_obj_align(c2, LV_ALIGN_BOTTOM_RIGHT, -2, -2);
        lv_obj_t *cb = lv_obj_create(box);
        lv_obj_set_size(cb, 13, 5);
        lv_obj_align(cb, LV_ALIGN_BOTTOM_MID, 0, -2);
        lv_obj_set_style_bg_color(cb, lv_color_hex(rain ? 0x64748B : 0x94A3B8), 0);
        lv_obj_set_style_border_width(cb, 0, 0);
        lv_obj_set_style_radius(cb, 3, 0);
        lv_obj_remove_flag(cb, LV_OBJ_FLAG_SCROLLABLE);
        if (rain) {
            lv_obj_t *d1 = color_dot(box, 2, COL_BLUE);
            lv_obj_align(d1, LV_ALIGN_BOTTOM_LEFT, 4, 0);
            lv_obj_t *d2 = color_dot(box, 2, COL_BLUE);
            lv_obj_align(d2, LV_ALIGN_BOTTOM_RIGHT, -4, 0);
        }
    }
}

/* 底部 6 页分页圆点（第 active_idx 个高亮成蓝胶囊） */
static void make_page_dots(lv_obj_t *parent, int active_idx)
{
    lv_obj_t *bar = lv_obj_create(parent);
    lv_obj_set_size(bar, LV_SIZE_CONTENT, 10);
    lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, 5, 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 6; ++i) {
        lv_obj_t *d = lv_obj_create(bar);
        bool on = (i == active_idx);
        lv_obj_set_size(d, on ? 16 : 5, 5);
        lv_obj_set_style_bg_color(d, lv_color_hex(on ? COL_BLUE : 0x94A3B8), 0);
        lv_obj_set_style_bg_opa(d, on ? LV_OPA_COVER : LV_OPA_50, 0);
        lv_obj_set_style_border_width(d, 0, 0);
        lv_obj_set_style_radius(d, 3, 0);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    }
}

/* Apple Activity 风格圆环 */
static void make_ring(lv_obj_t *parent, int size, int thick,
                      uint32_t bg_hex, uint32_t fg_hex,
                      const char *caption,
                      lv_obj_t **out_arc, lv_obj_t **out_val)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_set_size(arc, size, size);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_value(arc, 0);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, thick, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, thick, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(bg_hex), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(fg_hex), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);

    lv_obj_t *val = lv_label_create(arc);
    lv_label_set_text(val, "--");
    lv_obj_set_style_text_font(val, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(val, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(val, LV_ALIGN_CENTER, 0, -7);

    lv_obj_t *cap = lv_label_create(arc);
    lv_label_set_text(cap, caption);
    lv_obj_set_style_text_font(cap, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(cap, lv_color_hex(COL_TEXT_2), 0);
    lv_obj_align(cap, LV_ALIGN_CENTER, 0, 10);

    *out_arc = arc;
    *out_val = val;
}

static void fmt_rate_full(char *buf, size_t n, uint32_t kbps)
{
    if (kbps >= 1024) snprintf(buf, n, "%.1f MB/s", kbps / 1024.0f);
    else              snprintf(buf, n, "%u KB/s", (unsigned)kbps);
}

static int calc_work_progress(int h, int m, int off_h, int off_m)
{
    int start = 9 * 60;
    int end = off_h * 60 + off_m;
    if (end <= start) end = 18 * 60 + 30;
    int cur = h * 60 + m;
    if (cur <= start) return 0;
    if (cur >= end)   return 100;
    return (cur - start) * 100 / (end - start);
}

/* 固定每个字符的占位，避免比例字体的数字变化带动整行重新居中。 */
static void make_clock_row(lv_obj_t *parent, lv_obj_t *cells[8],
                           const lv_font_t *hm_font, const lv_font_t *sec_font,
                           int gap, int sec_bottom)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    const char *placeholder = "--:--:--";
    for (int i = 0; i < 8; ++i) {
        bool seconds = i >= 5;
        const lv_font_t *font = seconds ? sec_font : hm_font;
        char text[] = { placeholder[i], '\0' };
        int width = lv_font_get_glyph_width(font, text[0], 0);
        if (text[0] == '-') {
            for (char digit = '0'; digit <= '9'; ++digit) {
                int digit_width = lv_font_get_glyph_width(font, digit, 0);
                if (digit_width > width) width = digit_width;
            }
        }

        lv_obj_t *cell = cells[i] = lv_label_create(row);
        lv_obj_set_style_text_font(cell, font, 0);
        lv_obj_set_style_text_color(cell, lv_color_hex(seconds ? COL_TEXT_2 : COL_TEXT), 0);
        lv_obj_set_style_text_align(cell, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_all(cell, 0, 0);
        if (seconds) lv_obj_set_style_pad_bottom(cell, sec_bottom, 0);
        if (i == 5) lv_obj_set_style_margin_left(cell, gap, 0);
        lv_obj_set_size(cell, width, lv_font_get_line_height(font) + (seconds ? sec_bottom : 0));
        lv_label_set_long_mode(cell, LV_LABEL_LONG_CLIP);
        lv_label_set_text(cell, text);
    }
}

static void update_clock_row(lv_obj_t *cells[8], const struct tm *lt)
{
    char time_text[16];
    snprintf(time_text, sizeof(time_text), "%02d:%02d:%02d", lt->tm_hour, lt->tm_min, lt->tm_sec);
    for (int i = 0; i < 8; ++i) {
        if (lv_label_get_text(cells[i])[0] != time_text[i]) {
            char text[] = { time_text[i], '\0' };
            lv_label_set_text(cells[i], text);
        }
    }
}

/* ============================================================= 0. 综合 (OVERVIEW) */
static lv_obj_t *s_ov_date    = NULL;
static lv_obj_t *s_ov_w_pill  = NULL;
static lv_obj_t *s_ov_time[8];
static lv_obj_t *s_ov_bar     = NULL;
static lv_obj_t *s_ov_off_lbl = NULL;
static lv_obj_t *s_ov_usb_dot = NULL;
static lv_obj_t *s_ov_cpu_arc = NULL;
static lv_obj_t *s_ov_cpu_val = NULL;
static lv_obj_t *s_ov_mem_arc = NULL;
static lv_obj_t *s_ov_mem_val = NULL;
static lv_timer_t *s_ov_tmr   = NULL;
static char s_ov_last_w[32]   = {0};

static void overview_refresh(lv_timer_t *t)
{
    (void)t;
    desk_state_t st;
    desk_link_get_state(&st);
    char buf[64];

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);

    if (lt.tm_year + 1900 >= 2024) {
        static const char *kW[7] = {"周日","周一","周二","周三","周四","周五","周六"};
        snprintf(buf, sizeof(buf), "%d/%d %s", lt.tm_mon + 1, lt.tm_mday, kW[lt.tm_wday % 7]);
        if (s_ov_date) lv_label_set_text(s_ov_date, buf);

        update_clock_row(s_ov_time, &lt);

        int pct = calc_work_progress(lt.tm_hour, lt.tm_min, st.off_work_hour, st.off_work_min);
        if (s_ov_bar) lv_bar_set_value(s_ov_bar, pct, LV_ANIM_OFF);

        int diff = (st.off_work_hour * 60 + st.off_work_min) - (lt.tm_hour * 60 + lt.tm_min);
        if (diff > 0) snprintf(buf, sizeof(buf), "下班 %d时%02d分", diff / 60, diff % 60);
        else          snprintf(buf, sizeof(buf), "已下班");
        if (s_ov_off_lbl) lv_label_set_text(s_ov_off_lbl, buf);
    }

    if (s_ov_usb_dot) {
        lv_obj_set_style_bg_color(s_ov_usb_dot,
            lv_color_hex(st.host_online ? COL_GREEN : COL_TEXT_3), 0);
    }

    /* 天气变化时刷新迷你图标+温度胶囊 */
    char wkey[32];
    if (st.weather_valid) {
        snprintf(wkey, sizeof(wkey), "%d° %s|%s", st.temp_c, city_to_cn(st.city), st.cond);
    } else {
        snprintf(wkey, sizeof(wkey), "--°|");
    }
    if (s_ov_w_pill && strcmp(wkey, s_ov_last_w) != 0) {
        strncpy(s_ov_last_w, wkey, sizeof(s_ov_last_w) - 1);
        lv_obj_clean(s_ov_w_pill);
        if (st.weather_valid) {
            draw_mini_weather_icon(s_ov_w_pill, st.cond);
            snprintf(buf, sizeof(buf), "%d° %s", st.temp_c, city_to_cn(st.city));
        } else {
            snprintf(buf, sizeof(buf), "--°");
        }
        lv_obj_t *wl = lv_label_create(s_ov_w_pill);
        lv_label_set_text(wl, buf);
        lv_obj_set_style_text_font(wl, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(wl, lv_color_hex(COL_TEXT), 0);
    }

    if (st.sys_valid) {
        bool warm = (ui_get_theme() == UI_THEME_WARM_DAWN);
        if (s_ov_cpu_arc) {
            lv_arc_set_value(s_ov_cpu_arc, st.cpu_pct);
            lv_obj_set_style_arc_color(s_ov_cpu_arc,
                lv_color_hex(st.cpu_pct >= 80 ? COL_RED : (warm ? COL_CORAL : COL_BLUE)),
                LV_PART_INDICATOR);
        }
        snprintf(buf, sizeof(buf), "%d%%", st.cpu_pct);
        if (s_ov_cpu_val) lv_label_set_text(s_ov_cpu_val, buf);

        if (s_ov_mem_arc) {
            lv_arc_set_value(s_ov_mem_arc, st.mem_pct);
            lv_obj_set_style_arc_color(s_ov_mem_arc,
                lv_color_hex(st.mem_pct >= 85 ? COL_ORANGE : COL_EMERALD),
                LV_PART_INDICATOR);
        }
        snprintf(buf, sizeof(buf), "%d%%", st.mem_pct);
        if (s_ov_mem_val) lv_label_set_text(s_ov_mem_val, buf);
    } else {
        if (s_ov_cpu_val) lv_label_set_text(s_ov_cpu_val, "--");
        if (s_ov_mem_val) lv_label_set_text(s_ov_mem_val, "--");
    }
}

static lv_obj_t *overview_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    bool warm = (ui_get_theme() == UI_THEME_WARM_DAWN);
    s_ov_last_w[0] = '\0';

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *body = lv_obj_create(root);
    lv_obj_set_size(body, lv_pct(100), land ? 204 : 284);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_flex_flow(body, land ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);

    /* 左/上主玻璃卡：日期 + 迷你天气 + 大时钟(含秒) + 下班进度条 */
    lv_obj_t *lcard = glass_card(body, land ? 192 : lv_pct(100), land ? lv_pct(100) : 162, 22, LV_OPA_70);
    lv_obj_set_style_pad_all(lcard, 10, 0);
    lv_obj_set_flex_flow(lcard, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(lcard, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *top = lv_obj_create(lcard);
    lv_obj_set_size(top, lv_pct(100), 24);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);

    s_ov_date = lv_label_create(top);
    lv_label_set_text(s_ov_date, "12月13日 周日");
    lv_obj_set_style_text_font(s_ov_date, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_ov_date, lv_color_hex(COL_TEXT_2), 0);

    s_ov_w_pill = make_pill(top, 22, LV_OPA_90);
    lv_obj_set_style_pad_hor(s_ov_w_pill, 6, 0);

    /* 横屏卡片较窄，使用紧凑字号给固定占位留出空间。 */
    make_clock_row(lcard, s_ov_time,
                   land ? &lv_font_montserrat_48 : &ui_font_num_60,
                   land ? &lv_font_montserrat_16 : &lv_font_montserrat_28,
                   2, land ? 7 : 9);

    /* 底部下班进度条 + 倒计时胶囊 */
    lv_obj_t *foot = lv_obj_create(lcard);
    lv_obj_set_size(foot, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(foot, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(foot, 0, 0);
    lv_obj_set_style_pad_all(foot, 0, 0);
    lv_obj_set_flex_flow(foot, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(foot, 5, 0);
    lv_obj_remove_flag(foot, LV_OBJ_FLAG_SCROLLABLE);

    s_ov_bar = lv_bar_create(foot);
    lv_obj_set_size(s_ov_bar, lv_pct(100), 6);
    lv_bar_set_range(s_ov_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(0xDCE6F2), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ov_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ov_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ov_bar, lv_color_hex(warm ? COL_CORAL : COL_BLUE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(s_ov_bar, lv_color_hex(warm ? COL_ORANGE : COL_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(s_ov_bar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ov_bar, 3, LV_PART_INDICATOR);

    lv_obj_t *frow = lv_obj_create(foot);
    lv_obj_set_size(frow, lv_pct(100), 18);
    lv_obj_set_style_bg_opa(frow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(frow, 0, 0);
    lv_obj_set_style_pad_all(frow, 0, 0);
    lv_obj_set_flex_flow(frow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(frow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(frow, LV_OBJ_FLAG_SCROLLABLE);

    s_ov_off_lbl = lv_label_create(frow);
    lv_label_set_text(s_ov_off_lbl, "下班 --");
    lv_obj_set_style_text_font(s_ov_off_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_ov_off_lbl, lv_color_hex(COL_TEXT_2), 0);

    s_ov_usb_dot = color_dot(frow, 7, COL_GREEN);

    /* 右/下监控玻璃卡：仅 CPU + MEM 双环（无网速） */
    lv_obj_t *rcard = glass_card(body, land ? 100 : lv_pct(100), land ? lv_pct(100) : 114, 22, LV_OPA_70);
    lv_obj_set_style_pad_all(rcard, 6, 0);
    lv_obj_set_flex_flow(rcard, land ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rcard, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int ring_d = land ? 82 : 88;
    make_ring(rcard, ring_d, 8, warm ? 0xFBD9CC : 0xDCE6FF, warm ? COL_CORAL : COL_BLUE,
              "CPU", &s_ov_cpu_arc, &s_ov_cpu_val);
    make_ring(rcard, ring_d, 8, warm ? 0xD7F2DF : 0xD4F3E8, COL_EMERALD,
              "内存", &s_ov_mem_arc, &s_ov_mem_val);

    make_page_dots(root, 0);

    desk_link_send_view("overview");
    overview_refresh(NULL);
    s_ov_tmr = lv_timer_create(overview_refresh, 1000, NULL);
    return root;
}

static void overview_destroy(void)
{
    if (s_ov_tmr) { lv_timer_delete(s_ov_tmr); s_ov_tmr = NULL; }
    s_ov_date = s_ov_w_pill = NULL;
    memset(s_ov_time, 0, sizeof(s_ov_time));
    s_ov_bar = s_ov_off_lbl = s_ov_usb_dot = NULL;
    s_ov_cpu_arc = s_ov_cpu_val = s_ov_mem_arc = s_ov_mem_val = NULL;
}

/* ============================================================= 1. 时钟 (CLOCK - Apple StandBy) */
static lv_obj_t *s_ck_date    = NULL;
static lv_obj_t *s_ck_w_pill  = NULL;
static lv_obj_t *s_ck_time[8];
static lv_obj_t *s_ck_bar     = NULL;
static lv_obj_t *s_ck_off_lbl = NULL;
static lv_timer_t *s_ck_tmr   = NULL;
static char s_ck_last_w[32]   = {0};

static void clock_refresh(lv_timer_t *t)
{
    (void)t;
    desk_state_t st;
    desk_link_get_state(&st);
    char buf[64];

    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);

    if (lt.tm_year + 1900 >= 2024) {
        static const char *kW[7] = {"周日","周一","周二","周三","周四","周五","周六"};
        snprintf(buf, sizeof(buf), "%d月%d日 %s", lt.tm_mon + 1, lt.tm_mday, kW[lt.tm_wday % 7]);
        if (s_ck_date) lv_label_set_text(s_ck_date, buf);

        update_clock_row(s_ck_time, &lt);

        int pct = calc_work_progress(lt.tm_hour, lt.tm_min, st.off_work_hour, st.off_work_min);
        if (s_ck_bar) lv_bar_set_value(s_ck_bar, pct, LV_ANIM_OFF);

        int diff = (st.off_work_hour * 60 + st.off_work_min) - (lt.tm_hour * 60 + lt.tm_min);
        if (diff > 0) snprintf(buf, sizeof(buf), "距离下班 %d小时%02d分", diff / 60, diff % 60);
        else          snprintf(buf, sizeof(buf), "今日已下班");
        if (s_ck_off_lbl) lv_label_set_text(s_ck_off_lbl, buf);
    }

    char wkey[32];
    if (st.weather_valid) {
        snprintf(wkey, sizeof(wkey), "%d° %s|%s", st.temp_c, cond_to_cn(st.cond), st.cond);
    } else {
        snprintf(wkey, sizeof(wkey), "--°|");
    }
    if (s_ck_w_pill && strcmp(wkey, s_ck_last_w) != 0) {
        strncpy(s_ck_last_w, wkey, sizeof(s_ck_last_w) - 1);
        lv_obj_clean(s_ck_w_pill);
        if (st.weather_valid) {
            draw_mini_weather_icon(s_ck_w_pill, st.cond);
            snprintf(buf, sizeof(buf), "%d° %s", st.temp_c, cond_to_cn(st.cond));
        } else {
            snprintf(buf, sizeof(buf), "--°");
        }
        lv_obj_t *wl = lv_label_create(s_ck_w_pill);
        lv_label_set_text(wl, buf);
        lv_obj_set_style_text_font(wl, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(wl, lv_color_hex(COL_TEXT), 0);
    }
}

static lv_obj_t *clock_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    bool warm = (ui_get_theme() == UI_THEME_WARM_DAWN);
    s_ck_last_w[0] = '\0';

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *card = glass_card(root, lv_pct(100), land ? 204 : 284, 24, LV_OPA_70);
    lv_obj_set_style_pad_all(card, 16, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *top = lv_obj_create(card);
    lv_obj_set_size(top, lv_pct(100), 26);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(top, LV_OBJ_FLAG_SCROLLABLE);

    s_ck_date = lv_label_create(top);
    lv_label_set_text(s_ck_date, "12月13日 周日");
    lv_obj_set_style_text_font(s_ck_date, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(s_ck_date, lv_color_hex(COL_TEXT), 0);

    s_ck_w_pill = make_pill(top, 24, LV_OPA_90);

    make_clock_row(card, s_ck_time, &ui_font_num_60,
                   land ? &lv_font_montserrat_28 : &lv_font_montserrat_16, 4, 10);

    /* 底部工作进度条 + 倒计时胶囊 */
    lv_obj_t *bot = lv_obj_create(card);
    lv_obj_set_size(bot, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bot, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bot, 0, 0);
    lv_obj_set_style_pad_all(bot, 0, 0);
    lv_obj_set_flex_flow(bot, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(bot, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(bot, 8, 0);
    lv_obj_remove_flag(bot, LV_OBJ_FLAG_SCROLLABLE);

    s_ck_bar = lv_bar_create(bot);
    lv_obj_set_size(s_ck_bar, lv_pct(100), 8);
    lv_bar_set_range(s_ck_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ck_bar, lv_color_hex(0xDCE6F2), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ck_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ck_bar, 4, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ck_bar, lv_color_hex(warm ? COL_CORAL : COL_BLUE), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(s_ck_bar, lv_color_hex(warm ? COL_ORANGE : COL_CYAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(s_ck_bar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ck_bar, 4, LV_PART_INDICATOR);

    lv_obj_t *pill = make_pill(bot, 26, LV_OPA_90);
    color_dot(pill, 7, warm ? COL_CORAL : COL_ORANGE);
    s_ck_off_lbl = lv_label_create(pill);
    lv_label_set_text(s_ck_off_lbl, "距离下班 --");
    lv_obj_set_style_text_font(s_ck_off_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_ck_off_lbl, lv_color_hex(COL_TEXT), 0);

    make_page_dots(root, 1);

    desk_link_send_view("clock");
    clock_refresh(NULL);
    s_ck_tmr = lv_timer_create(clock_refresh, 1000, NULL);
    return root;
}

static void clock_destroy(void)
{
    if (s_ck_tmr) { lv_timer_delete(s_ck_tmr); s_ck_tmr = NULL; }
    s_ck_date = s_ck_w_pill = s_ck_bar = s_ck_off_lbl = NULL;
    memset(s_ck_time, 0, sizeof(s_ck_time));
}

/* ============================================================= 2. 天气 (仿 iOS 苹果天气) */
static lv_obj_t *s_wt_sky     = NULL;
static lv_obj_t *s_wt_city    = NULL;
static lv_obj_t *s_wt_cond    = NULL;
static lv_obj_t *s_wt_temp    = NULL;
static lv_obj_t *s_wt_hl      = NULL;
static lv_obj_t *s_wt_art     = NULL;
static lv_obj_t *s_wt_lo_lbl  = NULL;
static lv_obj_t *s_wt_hi_lbl  = NULL;
static lv_obj_t *s_wt_dot     = NULL;
static lv_obj_t *s_wt_rbar    = NULL;
static lv_obj_t *s_wt_feels   = NULL;
static lv_obj_t *s_wt_humid   = NULL;
static lv_obj_t *s_wt_wind    = NULL;
static lv_obj_t *s_wt_stat4   = NULL;
static lv_timer_t *s_wt_tmr   = NULL;
static char s_wt_last_cond[16] = {0};

static void weather_draw_art(lv_obj_t *box, const char *cond)
{
    lv_obj_clean(box);
    bool sunny = cond && (strcmp(cond, "Sunny") == 0 || strcmp(cond, "Clear") == 0);
    bool rain  = cond && (strcmp(cond, "Rain") == 0 || strcmp(cond, "Storm") == 0);
    bool snow  = cond && (strcmp(cond, "Snow") == 0);

    if (sunny) {
        /* 柔和外光晕 + 金色太阳 */
        lv_obj_t *halo = color_dot(box, 54, 0xFFE066);
        lv_obj_set_style_bg_opa(halo, 75, 0);
        lv_obj_center(halo);
        lv_obj_t *sun = color_dot(box, 38, 0xFFD60A);
        lv_obj_set_style_bg_grad_color(sun, lv_color_hex(0xFF9F0A), 0);
        lv_obj_set_style_bg_grad_dir(sun, LV_GRAD_DIR_VER, 0);
        lv_obj_center(sun);
        return;
    }

    if (!rain && !snow) {
        /* 多云：背后金色太阳探头 */
        lv_obj_t *sun = color_dot(box, 26, 0xFFD60A);
        lv_obj_set_style_bg_grad_color(sun, lv_color_hex(0xFF9F0A), 0);
        lv_obj_set_style_bg_grad_dir(sun, LV_GRAD_DIR_VER, 0);
        lv_obj_align(sun, LV_ALIGN_TOP_RIGHT, -6, 2);
    }

    /* 蓬松苹果风云朵 */
    lv_obj_t *c1 = color_dot(box, 26, 0xFFFFFF);
    lv_obj_set_style_bg_opa(c1, LV_OPA_90, 0);
    lv_obj_align(c1, LV_ALIGN_TOP_LEFT, 6, 12);

    lv_obj_t *c2 = color_dot(box, 22, 0xFFFFFF);
    lv_obj_set_style_bg_opa(c2, LV_OPA_90, 0);
    lv_obj_align(c2, LV_ALIGN_TOP_RIGHT, -8, 16);

    lv_obj_t *base = lv_obj_create(box);
    lv_obj_set_size(base, 46, 18);
    lv_obj_align(base, LV_ALIGN_TOP_MID, 0, 22);
    lv_obj_set_style_bg_color(base, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(base, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(base, 0, 0);
    lv_obj_set_style_radius(base, 9, 0);
    lv_obj_remove_flag(base, LV_OBJ_FLAG_SCROLLABLE);

    if (rain) {
        for (int i = 0; i < 3; ++i) {
            lv_obj_t *drop = lv_obj_create(box);
            lv_obj_set_size(drop, 4, 10);
            lv_obj_align(drop, LV_ALIGN_BOTTOM_LEFT, 13 + i * 13, -4);
            lv_obj_set_style_bg_color(drop, lv_color_hex(0x7DD3FC), 0);
            lv_obj_set_style_border_width(drop, 0, 0);
            lv_obj_set_style_radius(drop, 2, 0);
            lv_obj_remove_flag(drop, LV_OBJ_FLAG_SCROLLABLE);
        }
    } else if (snow) {
        for (int i = 0; i < 3; ++i) {
            lv_obj_t *fl = color_dot(box, 6, 0xE0F2FE);
            lv_obj_align(fl, LV_ALIGN_BOTTOM_LEFT, 12 + i * 13, -6);
        }
    }
}

static void weather_apply_sky(const char *cond)
{
    if (!s_wt_sky) return;
    uint32_t top_c = 0x3578C9, bot_c = 0x7ABAF7; /* 默认多云蓝天 */
    if (cond && (strcmp(cond, "Sunny") == 0 || strcmp(cond, "Clear") == 0)) {
        top_c = 0x1A73E8; bot_c = 0x62B6FF;
    } else if (cond && (strcmp(cond, "Rain") == 0 || strcmp(cond, "Storm") == 0)) {
        top_c = 0x263D57; bot_c = 0x567799;
    } else if (cond && strcmp(cond, "Snow") == 0) {
        top_c = 0x5684B0; bot_c = 0xA8CEEE;
    } else if (cond && strcmp(cond, "Fog") == 0) {
        top_c = 0x5A7288; bot_c = 0x99AEBF;
    }
    lv_obj_set_style_bg_color(s_wt_sky, lv_color_hex(top_c), 0);
    lv_obj_set_style_bg_grad_color(s_wt_sky, lv_color_hex(bot_c), 0);
    lv_obj_set_style_bg_grad_dir(s_wt_sky, LV_GRAD_DIR_VER, 0);
}

static lv_obj_t *make_ios_weather_tile(lv_obj_t *parent, lv_coord_t w, lv_coord_t h, const char *title)
{
    lv_obj_t *tile = lv_obj_create(parent);
    lv_obj_set_size(tile, w, h);
    lv_obj_set_style_bg_color(tile, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(tile, 46, 0);
    lv_obj_set_style_border_color(tile, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(tile, 1, 0);
    lv_obj_set_style_border_opa(tile, 65, 0);
    lv_obj_set_style_radius(tile, 12, 0);
    lv_obj_set_style_pad_hor(tile, 9, 0);
    lv_obj_set_style_pad_ver(tile, 4, 0);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *k = lv_label_create(tile);
    lv_label_set_text(k, title);
    lv_obj_set_style_text_font(k, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(k, lv_color_hex(0xE2EFFF), 0);

    lv_obj_t *v = lv_label_create(tile);
    lv_label_set_text(v, "--");
    lv_obj_set_style_text_font(v, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(v, lv_color_hex(0xFFFFFF), 0);
    return v;
}

static void weather_refresh(lv_timer_t *t)
{
    (void)t;
    desk_state_t st;
    desk_link_get_state(&st);
    char buf[64];

    if (st.weather_valid) {
        if (strcmp(s_wt_last_cond, st.cond) != 0) {
            strncpy(s_wt_last_cond, st.cond, sizeof(s_wt_last_cond) - 1);
            weather_apply_sky(st.cond);
            if (s_wt_art) weather_draw_art(s_wt_art, st.cond);
        }
        if (s_wt_city) lv_label_set_text(s_wt_city, city_to_cn(st.city));
        if (s_wt_cond) lv_label_set_text(s_wt_cond, cond_to_cn(st.cond));
        snprintf(buf, sizeof(buf), "%d°", st.temp_c);
        if (s_wt_temp) lv_label_set_text(s_wt_temp, buf);
        snprintf(buf, sizeof(buf), "最高 %d°  最低 %d°", st.high_c, st.low_c);
        if (s_wt_hl)   lv_label_set_text(s_wt_hl, buf);

        snprintf(buf, sizeof(buf), "%d°", st.low_c);
        if (s_wt_lo_lbl) lv_label_set_text(s_wt_lo_lbl, buf);
        snprintf(buf, sizeof(buf), "%d°", st.high_c);
        if (s_wt_hi_lbl) lv_label_set_text(s_wt_hi_lbl, buf);

        /* 温度彩条当前温度白点位置 */
        if (s_wt_dot && s_wt_rbar) {
            int span = st.high_c - st.low_c;
            int pct = 50;
            if (span > 0) {
                pct = (st.temp_c - st.low_c) * 100 / span;
                if (pct < 0) pct = 0;
                if (pct > 100) pct = 100;
            }
            int bw = lv_obj_get_width(s_wt_rbar);
            if (bw <= 12) bw = ui_is_landscape() ? 190 : 120;
            int x = (bw - 10) * pct / 100;
            lv_obj_align(s_wt_dot, LV_ALIGN_LEFT_MID, x, 0);
        }

        snprintf(buf, sizeof(buf), "%d°", st.feels_c);
        if (s_wt_feels) lv_label_set_text(s_wt_feels, buf);
        snprintf(buf, sizeof(buf), "%d%%", st.humid_pct);
        if (s_wt_humid) lv_label_set_text(s_wt_humid, buf);
        snprintf(buf, sizeof(buf), "%dkm/h", st.wind_kmh);
        if (s_wt_wind)  lv_label_set_text(s_wt_wind, buf);
        if (s_wt_stat4) lv_label_set_text(s_wt_stat4, cond_to_cn(st.cond));
    } else {
        if (s_wt_city)  lv_label_set_text(s_wt_city, "天气");
        if (s_wt_cond)  lv_label_set_text(s_wt_cond, st.host_online ? "离线" : "等待主机");
        if (s_wt_temp)  lv_label_set_text(s_wt_temp, "--°");
        if (s_wt_hl)    lv_label_set_text(s_wt_hl, "最高 --  最低 --");
    }
}

static lv_obj_t *weather_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    s_wt_last_cond[0] = '\0';

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* 仿 iOS 天空渐变主卡片 */
    s_wt_sky = lv_obj_create(root);
    lv_obj_set_size(s_wt_sky, lv_pct(100), land ? 204 : 284);
    lv_obj_set_style_bg_opa(s_wt_sky, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_wt_sky, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_width(s_wt_sky, 1, 0);
    lv_obj_set_style_border_opa(s_wt_sky, 90, 0);
    lv_obj_set_style_radius(s_wt_sky, 22, 0);
    lv_obj_set_style_pad_all(s_wt_sky, 12, 0);
    lv_obj_set_flex_flow(s_wt_sky, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_wt_sky, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(s_wt_sky, LV_OBJ_FLAG_SCROLLABLE);
    weather_apply_sky("Cloudy");

    /* 顶部 Hero 区：左 60px 大温度 + 中 城市/状况/高低 + 右 手绘天气插画 */
    lv_obj_t *hero = lv_obj_create(s_wt_sky);
    lv_obj_set_size(hero, lv_pct(100), land ? 74 : 112);
    lv_obj_set_style_bg_opa(hero, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hero, 0, 0);
    lv_obj_set_style_pad_all(hero, 0, 0);
    lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(hero, LV_OBJ_FLAG_SCROLLABLE);

    s_wt_temp = lv_label_create(hero);
    lv_label_set_text(s_wt_temp, "--°");
    lv_obj_set_style_text_font(s_wt_temp, &ui_font_num_60, 0);
    lv_obj_set_style_text_color(s_wt_temp, lv_color_hex(0xFFFFFF), 0);

    lv_obj_t *hmid = lv_obj_create(hero);
    lv_obj_set_size(hmid, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(hmid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hmid, 0, 0);
    lv_obj_set_style_pad_all(hmid, 0, 0);
    lv_obj_set_flex_flow(hmid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(hmid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(hmid, 4, 0);
    lv_obj_remove_flag(hmid, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *crow = lv_obj_create(hmid);
    lv_obj_set_size(crow, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(crow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(crow, 0, 0);
    lv_obj_set_style_pad_all(crow, 0, 0);
    lv_obj_set_flex_flow(crow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(crow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(crow, 6, 0);
    lv_obj_remove_flag(crow, LV_OBJ_FLAG_SCROLLABLE);

    s_wt_city = lv_label_create(crow);
    lv_label_set_text(s_wt_city, "上海");
    lv_obj_set_style_text_font(s_wt_city, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(s_wt_city, lv_color_hex(0xFFFFFF), 0);

    s_wt_cond = lv_label_create(crow);
    lv_label_set_text(s_wt_cond, "多云");
    lv_obj_set_style_text_font(s_wt_cond, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_wt_cond, lv_color_hex(0xE0F2FE), 0);

    s_wt_hl = lv_label_create(hmid);
    lv_label_set_text(s_wt_hl, "最高 --  最低 --");
    lv_obj_set_style_text_font(s_wt_hl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_wt_hl, lv_color_hex(0xE0F2FE), 0);

    s_wt_art = lv_obj_create(hero);
    lv_obj_set_size(s_wt_art, 60, 56);
    lv_obj_set_style_bg_opa(s_wt_art, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_wt_art, 0, 0);
    lv_obj_set_style_pad_all(s_wt_art, 0, 0);
    lv_obj_remove_flag(s_wt_art, LV_OBJ_FLAG_SCROLLABLE);
    weather_draw_art(s_wt_art, "Cloudy");

    /* 中部：Apple Weather 标志性温度区间彩条 */
    lv_obj_t *rcard = lv_obj_create(s_wt_sky);
    lv_obj_set_size(rcard, lv_pct(100), 26);
    lv_obj_set_style_bg_color(rcard, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(rcard, 42, 0);
    lv_obj_set_style_border_width(rcard, 0, 0);
    lv_obj_set_style_radius(rcard, 13, 0);
    lv_obj_set_style_pad_hor(rcard, 10, 0);
    lv_obj_set_style_pad_ver(rcard, 0, 0);
    lv_obj_set_flex_flow(rcard, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rcard, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(rcard, LV_OBJ_FLAG_SCROLLABLE);

    s_wt_lo_lbl = lv_label_create(rcard);
    lv_label_set_text(s_wt_lo_lbl, "--°");
    lv_obj_set_style_text_font(s_wt_lo_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_wt_lo_lbl, lv_color_hex(0xE0F2FE), 0);

    s_wt_rbar = lv_obj_create(rcard);
    lv_obj_set_size(s_wt_rbar, land ? 186 : 112, 8);
    lv_obj_set_style_bg_color(s_wt_rbar, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_bg_grad_color(s_wt_rbar, lv_color_hex(0xFBBF24), 0);
    lv_obj_set_style_bg_grad_dir(s_wt_rbar, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(s_wt_rbar, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_wt_rbar, 0, 0);
    lv_obj_set_style_radius(s_wt_rbar, 4, 0);
    lv_obj_set_style_pad_all(s_wt_rbar, 0, 0);
    lv_obj_remove_flag(s_wt_rbar, LV_OBJ_FLAG_SCROLLABLE);

    s_wt_dot = color_dot(s_wt_rbar, 10, 0xFFFFFF);
    lv_obj_set_style_border_color(s_wt_dot, lv_color_hex(0x0284C7), 0);
    lv_obj_set_style_border_width(s_wt_dot, 2, 0);
    lv_obj_align(s_wt_dot, LV_ALIGN_CENTER, 0, 0);

    s_wt_hi_lbl = lv_label_create(rcard);
    lv_label_set_text(s_wt_hi_lbl, "--°");
    lv_obj_set_style_text_font(s_wt_hi_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_wt_hi_lbl, lv_color_hex(0xFFFFFF), 0);

    /* 底部 2x2 iOS 毛玻璃指标卡（两行双列显式布局，防折行重叠） */
    lv_obj_t *grid = lv_obj_create(s_wt_sky);
    lv_obj_set_size(grid, lv_pct(100), land ? 68 : 104);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

    int tw = land ? 133 : 93;
    int th = land ? 31 : 48;

    lv_obj_t *row1 = lv_obj_create(grid);
    lv_obj_set_size(row1, lv_pct(100), th);
    lv_obj_set_style_bg_opa(row1, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row1, 0, 0);
    lv_obj_set_style_pad_all(row1, 0, 0);
    lv_obj_set_flex_flow(row1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(row1, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *row2 = lv_obj_create(grid);
    lv_obj_set_size(row2, lv_pct(100), th);
    lv_obj_set_style_bg_opa(row2, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row2, 0, 0);
    lv_obj_set_style_pad_all(row2, 0, 0);
    lv_obj_set_flex_flow(row2, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row2, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(row2, LV_OBJ_FLAG_SCROLLABLE);

    s_wt_feels = make_ios_weather_tile(row1, tw, th, "体感");
    s_wt_humid = make_ios_weather_tile(row1, tw, th, "湿度");
    s_wt_wind  = make_ios_weather_tile(row2, tw, th, "风速");
    s_wt_stat4 = make_ios_weather_tile(row2, tw, th, "状况");

    make_page_dots(root, 2);

    desk_link_send_view("weather");
    weather_refresh(NULL);
    s_wt_tmr = lv_timer_create(weather_refresh, 2000, NULL);
    return root;
}

static void weather_destroy(void)
{
    if (s_wt_tmr) { lv_timer_delete(s_wt_tmr); s_wt_tmr = NULL; }
    s_wt_sky = s_wt_city = s_wt_cond = s_wt_temp = s_wt_hl = s_wt_art = NULL;
    s_wt_lo_lbl = s_wt_hi_lbl = s_wt_dot = s_wt_rbar = NULL;
    s_wt_feels = s_wt_humid = s_wt_wind = s_wt_stat4 = NULL;
}

/* ============================================================= 3. 监控 (macOS 活动监视器) */
#define HIST_LEN 12
static lv_obj_t *s_mn_dot     = NULL;
static lv_obj_t *s_mn_st      = NULL;
static lv_obj_t *s_mn_cpu_arc = NULL;
static lv_obj_t *s_mn_cpu_val = NULL;
static lv_obj_t *s_mn_mem_arc = NULL;
static lv_obj_t *s_mn_mem_val = NULL;
static lv_obj_t *s_mn_bars[HIST_LEN];
static lv_obj_t *s_mn_dn      = NULL;
static lv_obj_t *s_mn_up      = NULL;
static lv_timer_t *s_mn_tmr   = NULL;
static uint8_t s_cpu_hist[HIST_LEN] = {0};

static void monitor_refresh(lv_timer_t *t)
{
    (void)t;
    desk_state_t st;
    desk_link_get_state(&st);
    char buf[48];

    if (s_mn_dot) {
        lv_obj_set_style_bg_color(s_mn_dot, lv_color_hex(st.host_online ? COL_GREEN : COL_TEXT_3), 0);
    }
    if (s_mn_st) {
        lv_label_set_text(s_mn_st, st.host_online ? "已连接" : "等待主机");
    }

    if (st.sys_valid) {
        memmove(s_cpu_hist, s_cpu_hist + 1, HIST_LEN - 1);
        s_cpu_hist[HIST_LEN - 1] = (uint8_t)(st.cpu_pct > 100 ? 100 : st.cpu_pct);

        if (s_mn_cpu_arc) {
            lv_arc_set_value(s_mn_cpu_arc, st.cpu_pct);
            lv_obj_set_style_arc_color(s_mn_cpu_arc,
                lv_color_hex(st.cpu_pct >= 80 ? COL_RED : COL_BLUE), LV_PART_INDICATOR);
        }
        snprintf(buf, sizeof(buf), "%d%%", st.cpu_pct);
        if (s_mn_cpu_val) lv_label_set_text(s_mn_cpu_val, buf);

        if (s_mn_mem_arc) {
            lv_arc_set_value(s_mn_mem_arc, st.mem_pct);
            lv_obj_set_style_arc_color(s_mn_mem_arc,
                lv_color_hex(st.mem_pct >= 85 ? COL_ORANGE : COL_EMERALD), LV_PART_INDICATOR);
        }
        snprintf(buf, sizeof(buf), "%d%%", st.mem_pct);
        if (s_mn_mem_val) lv_label_set_text(s_mn_mem_val, buf);

        /* 更新 12 柱实时 CPU 曲线 */
        for (int i = 0; i < HIST_LEN; ++i) {
            if (!s_mn_bars[i]) continue;
            int h = 6 + (s_cpu_hist[i] * 50) / 100;
            lv_obj_set_height(s_mn_bars[i], h);
            uint32_t col = s_cpu_hist[i] >= 80 ? COL_RED : (i == HIST_LEN - 1 ? COL_BLUE : 0x60A5FA);
            lv_obj_set_style_bg_color(s_mn_bars[i], lv_color_hex(col), 0);
        }

        char rs[20], ts[20];
        fmt_rate_full(rs, sizeof(rs), st.rx_kbps);
        fmt_rate_full(ts, sizeof(ts), st.tx_kbps);
        snprintf(buf, sizeof(buf), "↓ %s", rs);
        if (s_mn_dn) lv_label_set_text(s_mn_dn, buf);
        snprintf(buf, sizeof(buf), "↑ %s", ts);
        if (s_mn_up) lv_label_set_text(s_mn_up, buf);
    } else {
        if (s_mn_cpu_val) lv_label_set_text(s_mn_cpu_val, "--");
        if (s_mn_mem_val) lv_label_set_text(s_mn_mem_val, "--");
        if (s_mn_dn) lv_label_set_text(s_mn_dn, "↓ --");
        if (s_mn_up) lv_label_set_text(s_mn_up, "↑ --");
    }
}

static lv_obj_t *monitor_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    memset(s_mn_bars, 0, sizeof(s_mn_bars));

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* 顶栏 */
    lv_obj_t *hdr = lv_obj_create(root);
    lv_obj_set_size(hdr, lv_pct(100), 22);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 4, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ttl = lv_label_create(hdr);
    lv_label_set_text(ttl, "电脑监控");
    lv_obj_set_style_text_font(ttl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(ttl, lv_color_hex(COL_TEXT), 0);

    lv_obj_t *spill = make_pill(hdr, 20, LV_OPA_80);
    s_mn_dot = color_dot(spill, 6, COL_GREEN);
    s_mn_st = lv_label_create(spill);
    lv_label_set_text(s_mn_st, "已连接");
    lv_obj_set_style_text_font(s_mn_st, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_mn_st, lv_color_hex(COL_TEXT_2), 0);

    lv_obj_t *body = lv_obj_create(root);
    lv_obj_set_size(body, lv_pct(100), land ? 178 : 258);
    lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(body, 0, 0);
    lv_obj_set_style_pad_all(body, 0, 0);
    lv_obj_set_flex_flow(body, land ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);

    /* 左/上：CPU & 内存双环 */
    lv_obj_t *rcard = glass_card(body, land ? 112 : lv_pct(100), land ? lv_pct(100) : 114, 20, LV_OPA_70);
    lv_obj_set_style_pad_all(rcard, 8, 0);
    lv_obj_set_flex_flow(rcard, land ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rcard, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int ring_d = land ? 78 : 88;
    make_ring(rcard, ring_d, 8, 0xDCE6FF, COL_BLUE,    "CPU",  &s_mn_cpu_arc, &s_mn_cpu_val);
    make_ring(rcard, ring_d, 8, 0xD4F3E8, COL_EMERALD, "内存", &s_mn_mem_arc, &s_mn_mem_val);

    /* 右/下：实时 CPU 历史柱状图 + 网速上下行卡片 */
    lv_obj_t *right = glass_card(body, land ? 180 : lv_pct(100), land ? lv_pct(100) : 136, 20, LV_OPA_70);
    lv_obj_set_style_pad_all(right, 10, 0);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *cttl = lv_label_create(right);
    lv_label_set_text(cttl, "CPU 实时曲线");
    lv_obj_set_style_text_font(cttl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(cttl, lv_color_hex(COL_TEXT_2), 0);

    /* 12 柱实时曲线 */
    lv_obj_t *chart = lv_obj_create(right);
    lv_obj_set_size(chart, lv_pct(100), 62);
    lv_obj_set_style_bg_color(chart, lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_bg_opa(chart, LV_OPA_70, 0);
    lv_obj_set_style_border_width(chart, 0, 0);
    lv_obj_set_style_radius(chart, 12, 0);
    lv_obj_set_style_pad_hor(chart, 8, 0);
    lv_obj_set_style_pad_ver(chart, 4, 0);
    lv_obj_set_flex_flow(chart, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chart, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(chart, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < HIST_LEN; ++i) {
        lv_obj_t *b = lv_obj_create(chart);
        lv_obj_set_size(b, land ? 8 : 10, 8);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x93C5FD), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_radius(b, 4, 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        s_mn_bars[i] = b;
    }

    /* 下行 / 上行网速双胶囊 */
    lv_obj_t *nrow = lv_obj_create(right);
    lv_obj_set_size(nrow, lv_pct(100), 54);
    lv_obj_set_style_bg_opa(nrow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(nrow, 0, 0);
    lv_obj_set_style_pad_all(nrow, 0, 0);
    lv_obj_set_flex_flow(nrow, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(nrow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(nrow, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dp = make_pill(nrow, 24, LV_OPA_90);
    lv_obj_set_width(dp, lv_pct(100));
    lv_obj_set_flex_align(dp, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *dlk = lv_label_create(dp);
    lv_label_set_text(dlk, "下载");
    lv_obj_set_style_text_color(dlk, lv_color_hex(COL_TEXT_2), 0);
    s_mn_dn = lv_label_create(dp);
    lv_label_set_text(s_mn_dn, "↓ --");
    lv_obj_set_style_text_color(s_mn_dn, lv_color_hex(COL_BLUE), 0);

    lv_obj_t *up = make_pill(nrow, 24, LV_OPA_90);
    lv_obj_set_width(up, lv_pct(100));
    lv_obj_set_flex_align(up, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *ulk = lv_label_create(up);
    lv_label_set_text(ulk, "上传");
    lv_obj_set_style_text_color(ulk, lv_color_hex(COL_TEXT_2), 0);
    s_mn_up = lv_label_create(up);
    lv_label_set_text(s_mn_up, "↑ --");
    lv_obj_set_style_text_color(s_mn_up, lv_color_hex(COL_EMERALD), 0);

    make_page_dots(root, 3);

    desk_link_send_view("monitor");
    monitor_refresh(NULL);
    s_mn_tmr = lv_timer_create(monitor_refresh, 1000, NULL);
    return root;
}

static void monitor_destroy(void)
{
    if (s_mn_tmr) { lv_timer_delete(s_mn_tmr); s_mn_tmr = NULL; }
    s_mn_dot = s_mn_st = s_mn_cpu_arc = s_mn_cpu_val = NULL;
    s_mn_mem_arc = s_mn_mem_val = s_mn_dn = s_mn_up = NULL;
    memset(s_mn_bars, 0, sizeof(s_mn_bars));
}

/* ============================================================= 4. 番茄钟 (Apple Watch Timer) */
static lv_obj_t *s_tm_arc  = NULL;
static lv_obj_t *s_tm_val  = NULL;
static lv_obj_t *s_tm_st   = NULL;
static lv_obj_t *s_tm_pre  = NULL;
static lv_timer_t *s_tm_t  = NULL;
static int  s_tm_total     = 25 * 60;
static int  s_tm_left      = 25 * 60;
static bool s_tm_running   = false;

static int pomo_preset_sec(void)
{
    static const int kSec[3] = { 25 * 60, 45 * 60, 5 * 60 };
    return kSec[ui_get_pomo_preset() % 3];
}

static void pomo_update_ui(void)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%02d:%02d", s_tm_left / 60, s_tm_left % 60);
    if (s_tm_val) lv_label_set_text(s_tm_val, buf);
    if (s_tm_arc && s_tm_total > 0) {
        lv_arc_set_value(s_tm_arc, (s_tm_left * 100) / s_tm_total);
    }
    if (s_tm_st) {
        if (s_tm_left == 0) {
            lv_label_set_text(s_tm_st, "专注完成");
            lv_obj_set_style_text_color(s_tm_st, lv_color_hex(COL_GREEN), 0);
        } else if (s_tm_running) {
            lv_label_set_text(s_tm_st, "专注中");
            lv_obj_set_style_text_color(s_tm_st, lv_color_hex(COL_ORANGE), 0);
        } else {
            lv_label_set_text(s_tm_st, "已暂停");
            lv_obj_set_style_text_color(s_tm_st, lv_color_hex(COL_TEXT_2), 0);
        }
    }
    if (s_tm_pre) {
        snprintf(buf, sizeof(buf), "%d分钟", s_tm_total / 60);
        lv_label_set_text(s_tm_pre, buf);
    }
}

static void pomo_tick(lv_timer_t *t)
{
    (void)t;
    if (s_tm_running && s_tm_left > 0) {
        s_tm_left--;
        if (s_tm_left == 0) s_tm_running = false;
        pomo_update_ui();
    }
}

static lv_obj_t *pomo_app_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    int preset = pomo_preset_sec();
    if (!s_tm_running && s_tm_total != preset) {
        s_tm_total = preset;
        s_tm_left  = preset;
    }

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *card = glass_card(root, lv_pct(100), land ? 204 : 284, 24, LV_OPA_70);
    lv_obj_set_style_pad_all(card, 14, 0);
    lv_obj_set_flex_flow(card, land ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    int arc_sz = land ? 154 : 176;
    s_tm_arc = lv_arc_create(card);
    lv_obj_set_size(s_tm_arc, arc_sz, arc_sz);
    lv_arc_set_range(s_tm_arc, 0, 100);
    lv_arc_set_bg_angles(s_tm_arc, 0, 360);
    lv_arc_set_rotation(s_tm_arc, 270);
    lv_obj_remove_style(s_tm_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_tm_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_tm_arc, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_tm_arc, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_tm_arc, lv_color_hex(0xFCE5D2), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_tm_arc, lv_color_hex(COL_ORANGE), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_tm_arc, true, LV_PART_INDICATOR);

    s_tm_val = lv_label_create(s_tm_arc);
    lv_obj_set_style_text_font(s_tm_val, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_tm_val, lv_color_hex(COL_TEXT), 0);
    lv_obj_align(s_tm_val, LV_ALIGN_CENTER, 0, -8);

    s_tm_st = lv_label_create(s_tm_arc);
    lv_obj_set_style_text_font(s_tm_st, &ui_font_cn_14, 0);
    lv_obj_align(s_tm_st, LV_ALIGN_CENTER, 0, 18);

    lv_obj_t *info = lv_obj_create(card);
    lv_obj_set_size(info, land ? 106 : lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(info, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(info, 0, 0);
    lv_obj_set_style_pad_all(info, 0, 0);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(info, 10, 0);
    lv_obj_remove_flag(info, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ttl = lv_label_create(info);
    lv_label_set_text(ttl, "番茄钟");
    lv_obj_set_style_text_font(ttl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(ttl, lv_color_hex(COL_TEXT), 0);

    lv_obj_t *pp = make_pill(info, 26, LV_OPA_90);
    color_dot(pp, 7, COL_ORANGE);
    s_tm_pre = lv_label_create(pp);
    lv_obj_set_style_text_font(s_tm_pre, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_tm_pre, lv_color_hex(COL_TEXT), 0);

    lv_obj_t *hint = lv_label_create(info);
    lv_label_set_text(hint, "M 开始/暂停");
    lv_obj_set_style_text_font(hint, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(COL_TEXT_2), 0);

    make_page_dots(root, 4);

    desk_link_send_view("timer");
    pomo_update_ui();
    s_tm_t = lv_timer_create(pomo_tick, 1000, NULL);
    return root;
}

static void pomo_app_destroy(void)
{
    if (s_tm_t) { lv_timer_delete(s_tm_t); s_tm_t = NULL; }
    s_tm_arc = s_tm_val = s_tm_st = s_tm_pre = NULL;
}

static bool pomo_app_key(uint8_t mask)
{
    if (mask & KEY_MIDDLE) {
        if (s_tm_left == 0) s_tm_left = s_tm_total;
        s_tm_running = !s_tm_running;
        pomo_update_ui();
        return true;
    }
    return false;
}

/* ============================================================= 5. 桌搭小宠 (11MB storage 动态加载 .apf 多帧动图 + 内置 12 组保底) */
typedef enum {
    PET_IDLE = 0,
    PET_CODING,
    PET_HOT,
    PET_AI,
    PET_OFFWORK,
    PET_HAPPY,
    PET_DIZZY,
} pet_mood_t;

#define PET_MAX_FRAMES 16
#define PET_RX_MAX_BYTES (1280 * 1024)
#define PET_SLOT_FONT14  (PET_SPRITE_MAX + 0)
#define PET_SLOT_FONT16  (PET_SPRITE_MAX + 1)
#define PET_UPLOAD_SLOTS (PET_SPRITE_MAX + 2)

/* 11MB storage (高速 FATFS + 磨损均衡) 挂载与槽位索引（56 槽位，每状态最多 8 套动图） */
static bool              s_spiffs_ok = false;
static wl_handle_t       s_wl_handle = WL_INVALID_HANDLE;
static bool              s_slot_has_file[PET_SPRITE_MAX];
static bool              s_slot_has_builtin[PET_SPRITE_MAX];
static int8_t            s_slot_builtin_idx[PET_SPRITE_MAX];
static SemaphoreHandle_t s_apf_mtx = NULL;
static uint8_t          *s_rx_apf_buf = NULL;
static size_t            s_rx_apf_len = 0;
static int               s_apf_wr_slot = -1;
static volatile uint32_t s_pet_dirty_ver = 0;

/* 当前正在播放的动图帧缓存（按需动态加载到 8MB PSRAM，零碎片） */
static uint16_t         *s_anim_buf = NULL; /* PET_MAX_FRAMES * PET_SPRITE_W * PET_SPRITE_H */
static uint16_t          s_anim_delay[PET_MAX_FRAMES];
static int               s_anim_cnt = 0;
static int               s_anim_frame = 0;
static uint32_t          s_anim_acc_ms = 0;
static bool              s_notify_anim_active = false;

static const int kBuiltinToSlot[PET_SPRITE_CNT] = {
    PET_BASE_CODING + 0,  /* 00_coding_1  */
    PET_BASE_CODING + 1,  /* 01_coding_2  */
    PET_BASE_CODING + 2,  /* 02_coding_3  */
    PET_BASE_IDLE + 0,    /* 03_idle_1    */
    PET_BASE_IDLE + 1,    /* 04_idle_2    */
    PET_BASE_IDLE + 2,    /* 05_idle_3    */
    PET_BASE_HOT + 0,     /* 06_hot_1     */
    PET_BASE_AI + 0,      /* 07_ai_1      */
    PET_BASE_OFFWORK + 0, /* 08_offwork_1 */
    PET_BASE_OFFWORK + 1, /* 09_offwork_2 */
    PET_BASE_HAPPY + 0,   /* 10_happy_1   */
    PET_BASE_DIZZY + 0,   /* 11_dizzy_1   */
};

static void pet_slot_path(int slot, char *buf, size_t n)
{
    snprintf(buf, n, "/storage/p%02d.apf", slot);
}

static void pet_scan_storage(void)
{
    for (int i = 0; i < PET_SPRITE_MAX; ++i) {
        s_slot_has_file[i] = false;
        if (!s_spiffs_ok) continue;
        char path[32];
        pet_slot_path(i, path, sizeof(path));
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size >= 16) {
            s_slot_has_file[i] = true;
        }
    }
}

static void pet_storage_init(void)
{
    if (s_apf_mtx) return;
    s_apf_mtx = xSemaphoreCreateMutex();

    for (int i = 0; i < PET_SPRITE_MAX; ++i) {
        s_slot_has_builtin[i] = false;
        s_slot_builtin_idx[i] = -1;
    }
    for (int i = 0; i < PET_SPRITE_CNT; ++i) {
        int sl = kBuiltinToSlot[i];
        s_slot_has_builtin[sl] = true;
        s_slot_builtin_idx[sl] = (int8_t)i;
    }

    const esp_vfs_fat_mount_config_t mount_cfg = {
        .max_files = 6,
        .format_if_mount_failed = true,
        .allocation_unit_size = 4096,
    };
    esp_err_t ret = esp_vfs_fat_spiflash_mount_rw_wl("/storage", "storage", &mount_cfg, &s_wl_handle);
    if (ret == ESP_OK) {
        s_spiffs_ok = true;
        ESP_LOGI("pet", "FATFS /storage mounted (11MB WL)");
        pet_scan_storage();
        ui_font_ext_reload();
    } else {
        ESP_LOGW("pet", "FATFS /storage mount failed: %s", esp_err_to_name(ret));
    }
}

/* 15 行 RGB565 PackBits RLE 解码（高 bit=1 为重复像素 run，高 bit=0 为字面像素段） */
static bool rle565_decode(const uint8_t *src, size_t src_len, uint16_t *dst, size_t dst_pixels)
{
    size_t si = 0, di = 0;
    while (si < src_len && di < dst_pixels) {
        uint8_t ctrl = src[si++];
        if (ctrl & 0x80) {
            size_t run = (size_t)(ctrl & 0x7F) + 1;
            if (si + 2 > src_len) return false;
            uint16_t px = (uint16_t)src[si] | ((uint16_t)src[si + 1] << 8);
            si += 2;
            while (run-- && di < dst_pixels) dst[di++] = px;
        } else {
            size_t cnt = (size_t)(ctrl & 0x7F) + 1;
            if (si + cnt * 2 > src_len) return false;
            while (cnt-- && di < dst_pixels) {
                dst[di++] = (uint16_t)src[si] | ((uint16_t)src[si + 1] << 8);
                si += 2;
            }
        }
    }
    return di == dst_pixels;
}

/* APF2 解码：帧首 512B 为 256 色 RGB565 调色板，后续为 PackBits RLE8 索引流（体积缩减 3 倍） */
static bool rle8_pal_decode(const uint8_t *src, size_t src_len, uint16_t *dst, size_t dst_pixels)
{
    if (src_len < 512) return false;
    uint16_t pal[256];
    for (int i = 0; i < 256; ++i) {
        pal[i] = (uint16_t)src[i * 2] | ((uint16_t)src[i * 2 + 1] << 8);
    }
    size_t si = 512, di = 0;
    while (si < src_len && di < dst_pixels) {
        uint8_t ctrl = src[si++];
        if (ctrl & 0x80) {
            size_t run = (size_t)(ctrl & 0x7F) + 1;
            if (si >= src_len) return false;
            uint16_t px = pal[src[si++]];
            while (run-- && di < dst_pixels) dst[di++] = px;
        } else {
            size_t cnt = (size_t)(ctrl & 0x7F) + 1;
            if (si + cnt > src_len) return false;
            while (cnt-- && di < dst_pixels) dst[di++] = pal[src[si++]];
        }
    }
    return di == dst_pixels;
}

static bool apf_verify_buffer(const uint8_t *buf, size_t len)
{
    if (!buf || len < 12) return false;
    if (buf[0] != 'A' || buf[1] != 'P' || buf[2] != 'F' || (buf[3] != '1' && buf[3] != '2')) return false;
    uint16_t w = (uint16_t)buf[4] | ((uint16_t)buf[5] << 8);
    uint16_t h = (uint16_t)buf[6] | ((uint16_t)buf[7] << 8);
    uint16_t fcnt = (uint16_t)buf[8] | ((uint16_t)buf[9] << 8);
    if (w != PET_SPRITE_W || h != PET_SPRITE_H || fcnt < 1 || fcnt > PET_MAX_FRAMES) return false;
    size_t pos = 12;
    for (int f = 0; f < fcnt; ++f) {
        if (pos + 6 > len) return false;
        uint32_t flen = (uint32_t)buf[pos + 2] | ((uint32_t)buf[pos + 3] << 8) |
                        ((uint32_t)buf[pos + 4] << 16) | ((uint32_t)buf[pos + 5] << 24);
        pos += 6;
        if (flen == 0 || flen > PET_SPRITE_BYTES * 2 || pos + flen > len) return false;
        pos += flen;
    }
    return pos == len;
}

static bool cnf1_verify_buffer(const uint8_t *buf, size_t len)
{
    if (!buf || len < 16) return false;
    if (buf[0] != 'C' || buf[1] != 'N' || buf[2] != 'F' || buf[3] != '1') return false;
    uint16_t cnt = (uint16_t)buf[8] | ((uint16_t)buf[9] << 8);
    uint32_t bsz = (uint32_t)buf[12] | ((uint32_t)buf[13] << 8) |
                   ((uint32_t)buf[14] << 16) | ((uint32_t)buf[15] << 24);
    return cnt > 0 && (16u + (size_t)cnt * 16u + (size_t)bsz == len);
}

static bool apf_on_begin(int slot)
{
    pet_storage_init();
    if (!s_spiffs_ok || !s_apf_mtx || slot < 0 || slot >= PET_UPLOAD_SLOTS) return false;
    if (xSemaphoreTake(s_apf_mtx, pdMS_TO_TICKS(500)) != pdTRUE) return false;
    if (!s_rx_apf_buf) {
        s_rx_apf_buf = heap_caps_malloc(PET_RX_MAX_BYTES, MALLOC_CAP_SPIRAM);
    }
    s_rx_apf_len = 0;
    s_apf_wr_slot = s_rx_apf_buf ? slot : -1;
    xSemaphoreGive(s_apf_mtx);
    return s_rx_apf_buf != NULL;
}

static bool apf_on_chunk(int slot, const uint8_t *data, size_t len)
{
    if (!s_apf_mtx || !data || len == 0) return false;
    bool ok = false;
    if (xSemaphoreTake(s_apf_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_rx_apf_buf && s_apf_wr_slot == slot && s_rx_apf_len + len <= PET_RX_MAX_BYTES) {
            memcpy(s_rx_apf_buf + s_rx_apf_len, data, len);
            s_rx_apf_len += len;
            ok = true;
        }
        xSemaphoreGive(s_apf_mtx);
    }
    return ok;
}

static void apf_on_end(int slot)
{
    if (!s_apf_mtx) return;
    if (xSemaphoreTake(s_apf_mtx, pdMS_TO_TICKS(1000)) == pdTRUE) {
        if (s_rx_apf_buf && s_apf_wr_slot == slot) {
            bool is_font = (slot == PET_SLOT_FONT14 || slot == PET_SLOT_FONT16);
            bool valid = is_font ? cnf1_verify_buffer(s_rx_apf_buf, s_rx_apf_len)
                                 : apf_verify_buffer(s_rx_apf_buf, s_rx_apf_len);
            if (valid) {
                char path[32];
                if (slot == PET_SLOT_FONT14)      snprintf(path, sizeof(path), "/storage/cn14.bin");
                else if (slot == PET_SLOT_FONT16) snprintf(path, sizeof(path), "/storage/cn16.bin");
                else                              pet_slot_path(slot, path, sizeof(path));
                FILE *fp = fopen(path, "wb");
                if (fp) {
                    size_t wr = fwrite(s_rx_apf_buf, 1, s_rx_apf_len, fp);
                    fclose(fp);
                    if (wr == s_rx_apf_len) {
                        if (is_font) {
                            ui_font_ext_reload();
                        } else {
                            s_slot_has_file[slot] = true;
                            s_pet_dirty_ver++;
                        }
                        ESP_LOGI("pet", "Saved %s (%u bytes)", path, (unsigned)wr);
                    } else {
                        unlink(path);
                        ESP_LOGW("pet", "Short write on %s", path);
                    }
                }
            } else {
                ESP_LOGW("pet", "Rejected corrupt upload slot %d (%u bytes)", slot, (unsigned)s_rx_apf_len);
            }
            s_apf_wr_slot = -1;
            s_rx_apf_len = 0;
        }
        xSemaphoreGive(s_apf_mtx);
    }
}

static void apf_on_reset(void)
{
    pet_storage_init();
    if (!s_apf_mtx) return;
    if (xSemaphoreTake(s_apf_mtx, pdMS_TO_TICKS(1000)) == pdTRUE) {
        s_apf_wr_slot = -1;
        s_rx_apf_len = 0;
        for (int i = 0; i < PET_SPRITE_MAX; ++i) {
            if (s_slot_has_file[i]) {
                char path[32];
                pet_slot_path(i, path, sizeof(path));
                unlink(path);
                s_slot_has_file[i] = false;
            }
        }
        s_pet_dirty_ver++;
        xSemaphoreGive(s_apf_mtx);
    }
}

static bool pet_slot_available(int slot)
{
    if (slot < 0 || slot >= PET_SPRITE_MAX) return false;
    return s_slot_has_file[slot] || s_slot_has_builtin[slot];
}

/* 动态从 /storage/pXX.apf 或内置 zlib 加载当前槽位的全部帧到 PSRAM */
static bool pet_load_slot_anim(int slot)
{
    if (!s_anim_buf) {
        s_anim_buf = heap_caps_malloc((size_t)PET_MAX_FRAMES * PET_SPRITE_BYTES, MALLOC_CAP_SPIRAM);
        if (!s_anim_buf) return false;
    }
    s_anim_cnt = 0;
    s_anim_frame = 0;
    s_anim_acc_ms = 0;

    /* 1. 优先从 11MB /storage 动态加载 .apf 多帧动图 */
    if (s_spiffs_ok && s_slot_has_file[slot] && s_apf_mtx &&
        xSemaphoreTake(s_apf_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
        char path[32];
        pet_slot_path(slot, path, sizeof(path));
        FILE *fp = fopen(path, "rb");
        if (fp) {
            uint8_t hdr[12];
            if (fread(hdr, 1, 12, fp) == 12 &&
                hdr[0] == 'A' && hdr[1] == 'P' && hdr[2] == 'F' && (hdr[3] == '1' || hdr[3] == '2')) {
                bool is_apf2 = (hdr[3] == '2');
                uint16_t w = (uint16_t)hdr[4] | ((uint16_t)hdr[5] << 8);
                uint16_t h = (uint16_t)hdr[6] | ((uint16_t)hdr[7] << 8);
                uint16_t fcnt = (uint16_t)hdr[8] | ((uint16_t)hdr[9] << 8);
                if (w == PET_SPRITE_W && h == PET_SPRITE_H && fcnt >= 1 && fcnt <= PET_MAX_FRAMES) {
                    bool all_ok = true;
                    for (int f = 0; f < fcnt; ++f) {
                        uint8_t fhdr[6];
                        if (fread(fhdr, 1, 6, fp) != 6) { all_ok = false; break; }
                        uint16_t dms = (uint16_t)fhdr[0] | ((uint16_t)fhdr[1] << 8);
                        uint32_t flen = (uint32_t)fhdr[2] | ((uint32_t)fhdr[3] << 8) |
                                        ((uint32_t)fhdr[4] << 16) | ((uint32_t)fhdr[5] << 24);
                        if (flen == 0 || flen > PET_SPRITE_BYTES * 2) { all_ok = false; break; }
                        uint8_t *tmp = heap_caps_malloc(flen, MALLOC_CAP_SPIRAM);
                        if (!tmp) { all_ok = false; break; }
                        uint16_t *dst_f = s_anim_buf + (size_t)f * (PET_SPRITE_W * PET_SPRITE_H);
                        bool ok = (fread(tmp, 1, flen, fp) == flen) &&
                                  (is_apf2 ? rle8_pal_decode(tmp, flen, dst_f, PET_SPRITE_W * PET_SPRITE_H)
                                           : rle565_decode(tmp, flen, dst_f, PET_SPRITE_W * PET_SPRITE_H));
                        heap_caps_free(tmp);
                        if (!ok) { all_ok = false; break; }
                        s_anim_delay[f] = (dms >= 50 && dms <= 2000) ? dms : 100;
                        s_anim_cnt++;
                    }
                    if (!all_ok || s_anim_cnt != fcnt) s_anim_cnt = 0;
                }
            }
            fclose(fp);
        }
        xSemaphoreGive(s_apf_mtx);
    }

    if (s_anim_cnt > 0) return true;

    /* 2. 兜底回退到内置奶白布丁猫单帧（脱离存储照常可用） */
    int bi = (slot >= 0 && slot < PET_SPRITE_MAX) ? s_slot_builtin_idx[slot] : -1;
    if (bi < 0 || bi >= PET_SPRITE_CNT) return false;

    tinfl_decompressor *decomp = heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM);
    if (!decomp) return false;
    tinfl_init(decomp);
    size_t in_bytes = g_pet_builtin_sprites[bi].len;
    size_t out_bytes = PET_SPRITE_BYTES;
    tinfl_status st = tinfl_decompress(
        decomp,
        g_pet_builtin_sprites[bi].data, &in_bytes,
        (uint8_t *)s_anim_buf, (uint8_t *)s_anim_buf, &out_bytes,
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    heap_caps_free(decomp);
    if (st == TINFL_STATUS_DONE && out_bytes == PET_SPRITE_BYTES) {
        s_anim_cnt = 1;
        s_anim_delay[0] = 250;
        return true;
    }
    return false;
}

static lv_obj_t *s_pet_stage = NULL;
static lv_obj_t *s_pet_img   = NULL;
static lv_obj_t *s_pet_dot   = NULL;
static lv_obj_t *s_pet_say   = NULL;
static lv_timer_t *s_pet_tmr = NULL;
static lv_image_dsc_t s_pet_dsc;

static uint32_t s_pet_tick     = 0; /* 50ms per tick */
static int      s_pet_happy_t  = 0;
static int      s_pet_dizzy_t  = 0;
static int      s_pet_cur_slot = -1;
static uint32_t s_pet_seen_ver = 0;
static pet_mood_t s_pet_last_mood = PET_IDLE;
static int      s_pet_var_idx  = 0;
static int16_t  s_pet_ax = 0, s_pet_ay = 0, s_pet_az = 0;
static bool     s_pet_imu_init = false;
static int      s_pet_active_hold = 0;
static bool     s_pet_hot = false;
static pet_mood_t s_pet_mood_eff = PET_IDLE;
static uint32_t s_pet_mood_since = 0;

static int pet_mood_base(pet_mood_t mood)
{
    switch (mood) {
    case PET_CODING:  return PET_BASE_CODING;
    case PET_HOT:     return PET_BASE_HOT;
    case PET_AI:      return PET_BASE_AI;
    case PET_OFFWORK: return PET_BASE_OFFWORK;
    case PET_HAPPY:   return PET_BASE_HAPPY;
    case PET_DIZZY:   return PET_BASE_DIZZY;
    default:          return PET_BASE_IDLE;
    }
}

static int pet_pick_slot(pet_mood_t mood, int var_idx)
{
    int base = pet_mood_base(mood);
    int avail[PET_VARIANTS_PER_STATE];
    int cnt = 0;

    /* 1. 只要当前状态有导入的自定义动图，就只轮播自定义包，绝不混入内置猫 */
    for (int i = 0; i < PET_VARIANTS_PER_STATE; ++i) {
        if (s_slot_has_file[base + i]) avail[cnt++] = base + i;
    }
    if (cnt > 0) return avail[var_idx % cnt];

    /* 2. 若当前状态缺图但其它槽位有自定义包，优先用自定义包的 idle_1 兜底，防止串角 */
    for (int i = 0; i < PET_VARIANTS_PER_STATE; ++i) {
        if (s_slot_has_file[PET_BASE_IDLE + i]) return PET_BASE_IDLE + i;
    }

    /* 3. 完全未导入自定义包（或已还原）时，使用内置奶白布丁猫 */
    for (int i = 0; i < PET_VARIANTS_PER_STATE; ++i) {
        if (s_slot_has_builtin[base + i]) avail[cnt++] = base + i;
    }
    if (cnt > 0) return avail[var_idx % cnt];
    if (pet_slot_available(PET_BASE_IDLE)) return PET_BASE_IDLE;
    return -1;
}

static void pet_show_frame(int fidx)
{
    if (!s_pet_img || !s_anim_buf || fidx < 0 || fidx >= s_anim_cnt) return;
    memset(&s_pet_dsc, 0, sizeof(s_pet_dsc));
    s_pet_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_pet_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_pet_dsc.header.w = PET_SPRITE_W;
    s_pet_dsc.header.h = PET_SPRITE_H;
    s_pet_dsc.header.stride = PET_SPRITE_W * 2;
    s_pet_dsc.data_size = PET_SPRITE_BYTES;
    s_pet_dsc.data = (const uint8_t *)(s_anim_buf + (size_t)fidx * (PET_SPRITE_W * PET_SPRITE_H));
    lv_image_set_src(s_pet_img, &s_pet_dsc);
    lv_obj_invalidate(s_pet_img);
}

static void pet_anim_cb(lv_timer_t *t)
{
    (void)t;
    if (s_notify_anim_active) return;
    s_pet_tick++;

    /* 1. 每 250ms 检测一次重力感应摇一摇（仅检测真实剧烈晃动，避免 90° 横竖屏旋转误触发眩晕） */
    if ((s_pet_tick % 5) == 0 && board_imu_ready()) {
        int16_t ax = 0, ay = 0, az = 0;
        if (board_imu_read_xyz(&ax, &ay, &az)) {
            if (s_pet_imu_init) {
                int dx = ax - s_pet_ax; if (dx < 0) dx = -dx;
                int dy = ay - s_pet_ay; if (dy < 0) dy = -dy;
                int dz = az - s_pet_az; if (dz < 0) dz = -dz;
                /* 静态旋转总重力模长约 1000mg 不变；真正摇晃时合加速度会显著偏离 1g */
                int32_t mag2 = (int32_t)ax * ax + (int32_t)ay * ay + (int32_t)az * az;
                bool linear_jerk = (mag2 > 2250000L || mag2 < 360000L); /* >1.5g 或 <0.6g */
                if ((dx + dy + dz > 900) && linear_jerk) s_pet_dizzy_t = 70; /* 3.5 秒 */
            }
            s_pet_ax = ax; s_pet_ay = ay; s_pet_az = az;
            s_pet_imu_init = true;
        }
    }

    if (s_pet_dizzy_t > 0) s_pet_dizzy_t--;
    if (s_pet_happy_t > 0) s_pet_happy_t--;

    /* 2. 判定联动状态 */
    desk_state_t st;
    desk_link_get_state(&st);
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    bool is_offwork = (lt.tm_year + 1900 >= 2024) &&
                      ((lt.tm_hour * 60 + lt.tm_min) >= (st.off_work_hour * 60 + st.off_work_min));

    /* 防抖：键鼠停顿 / CPU 在阈值附近抖动时不要来回切换表情 */
    if (st.pc_active) s_pet_active_hold = 600; /* 最近有操作后保持 30 秒“搬砖” */
    else if (s_pet_active_hold > 0) s_pet_active_hold--;
    if (st.sys_valid) {
        if (st.cpu_pct >= 75) s_pet_hot = true;
        else if (st.cpu_pct < 65) s_pet_hot = false;
    } else {
        s_pet_hot = false;
    }

    pet_mood_t mood = PET_IDLE;
    if (s_pet_dizzy_t > 0)                     mood = PET_DIZZY;
    else if (s_pet_happy_t > 0)                mood = PET_HAPPY;
    else if (s_pet_hot)                        mood = PET_HOT;
    else if (st.ai_working)                    mood = PET_AI;
    else if (is_offwork)                       mood = PET_OFFWORK;
    else if (s_pet_active_hold > 0)            mood = PET_CODING;

    /* 自动状态之间至少停留 8 秒；摇晃 / 摸头等用户交互立即响应 */
    if (mood != s_pet_mood_eff) {
        bool user_evt = (mood == PET_DIZZY || mood == PET_HAPPY || s_pet_mood_eff == PET_DIZZY ||
                         s_pet_mood_eff == PET_HAPPY);
        if (user_evt || s_pet_tick - s_pet_mood_since >= 160 || s_pet_mood_since == 0) {
            s_pet_mood_eff = mood;
            s_pet_mood_since = s_pet_tick ? s_pet_tick : 1;
        }
    }
    mood = s_pet_mood_eff;

    /* 同状态每 6 秒（120 × 50ms）自动轮换下一套动图 */
    if (mood != s_pet_last_mood) {
        s_pet_last_mood = mood;
        s_pet_var_idx = 0;
    } else if ((s_pet_tick % 120) == 0) {
        s_pet_var_idx++;
    }

    int slot = pet_pick_slot(mood, s_pet_var_idx);
    if (slot >= 0 && (slot != s_pet_cur_slot || s_pet_seen_ver != s_pet_dirty_ver)) {
        if (pet_load_slot_anim(slot)) {
            s_pet_cur_slot = slot;
            s_pet_seen_ver = s_pet_dirty_ver;
            pet_show_frame(0);
        }
    }

    /* 3. 多帧动图按每帧真实延迟推进 */
    if (s_anim_cnt > 1) {
        s_anim_acc_ms += 50;
        if (s_anim_acc_ms >= s_anim_delay[s_anim_frame]) {
            s_anim_acc_ms = 0;
            s_anim_frame = (s_anim_frame + 1) % s_anim_cnt;
            pet_show_frame(s_anim_frame);
        }
    }

    /* 4. 每 250ms 更新呼吸浮动与状态文字 */
    if ((s_pet_tick % 5) != 0 && s_pet_tick != 1) return;

    uint32_t bt = s_pet_tick / 5;
    int ox = 0, oy = (bt % 4 < 2) ? -2 : 2;
    if (s_anim_cnt > 1) {
        /* 真多帧动图自身已有动作，保持轻微浮动防晕 */
        ox = 0; oy = 0;
    } else if (mood == PET_DIZZY || mood == PET_HOT) {
        ox = (bt & 1) ? -3 : 3; oy = 0;
    } else if (mood == PET_CODING) {
        oy = (bt & 1) ? -2 : 1;
    } else if (mood == PET_HAPPY || mood == PET_OFFWORK || mood == PET_AI) {
        oy = (bt & 1) ? -5 : 2;
    }
    if (s_pet_img) lv_obj_align(s_pet_img, LV_ALIGN_TOP_MID, ox, (ui_is_landscape() ? 0 : 44) + oy);

    char say[48];
    const char *tag = "发呆中";
    uint32_t tag_col = COL_EMERALD;
    int v = slot >= 0 ? (slot % PET_VARIANTS_PER_STATE) : 0;

    switch (mood) {
    case PET_DIZZY:
        tag = "眩晕中"; tag_col = COL_PURPLE;
        snprintf(say, sizeof(say), "别摇啦 晕乎乎~");
        break;
    case PET_HAPPY:
        tag = "超开心"; tag_col = 0xEC4899;
        snprintf(say, sizeof(say), "摸摸头 最喜欢你啦~");
        break;
    case PET_HOT:
        tag = "过热啦"; tag_col = COL_RED;
        snprintf(say, sizeof(say), "CPU 冒烟啦 %d%%", st.cpu_pct);
        break;
    case PET_AI:
        tag = "AI 干活"; tag_col = COL_PURPLE;
        snprintf(say, sizeof(say), "给 AI 挥荧光棒打气！");
        break;
    case PET_OFFWORK:
        tag = "下班啦"; tag_col = COL_ORANGE;
        snprintf(say, sizeof(say), (v & 1) == 0 ? "戴上墨镜 准备下班！" : "下班啦 开心蹦高高！");
        break;
    case PET_CODING:
        tag = "搬砖中"; tag_col = COL_BLUE;
        if (v % 3 == 0)      snprintf(say, sizeof(say), "哒哒哒 努力敲代码中...");
        else if (v % 3 == 1) snprintf(say, sizeof(say), "嗯... 这个思路很棒！");
        else                 snprintf(say, sizeof(say), "喝口热咖啡 继续加油~");
        break;
    default:
        tag = st.host_online ? "摸鱼中" : "待机中"; tag_col = COL_EMERALD;
        if (v % 3 == 0)      snprintf(say, sizeof(say), "歪头好奇 · M 摸摸头");
        else if (v % 3 == 1) snprintf(say, sizeof(say), "呼噜呼噜 打瞌睡 zZ");
        else                 snprintf(say, sizeof(say), "偷偷看看老板在不在...");
        break;
    }

    if (s_pet_dot) lv_obj_set_style_bg_color(s_pet_dot, lv_color_hex(tag_col), 0);
    if (s_pet_say) lv_label_set_text(s_pet_say, say);
}

static lv_obj_t *pet_app_create(lv_obj_t *parent)
{
    bool land = ui_is_landscape();
    pet_storage_init();
    s_pet_tick = 0;
    s_pet_cur_slot = -1;
    s_pet_imu_init = false;
    s_pet_dizzy_t = 0;
    s_pet_active_hold = 0;
    s_pet_hot = false;
    s_pet_mood_eff = PET_IDLE;
    s_pet_mood_since = 0;

    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* 全屏纯净白大画布：去掉顶部标题和状态栏，宠物铺满屏幕 + 底部紧凑气泡说话 */
    lv_obj_t *card = glass_card(root, lv_pct(100), land ? 214 : 292, 20, LV_OPA_COVER);
    lv_obj_set_style_pad_all(card, 0, 0);

    s_pet_stage = lv_obj_create(card);
    lv_obj_set_size(s_pet_stage, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(s_pet_stage, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_pet_stage, 0, 0);
    lv_obj_set_style_pad_all(s_pet_stage, 0, 0);
    lv_obj_remove_flag(s_pet_stage, LV_OBJ_FLAG_SCROLLABLE);

    s_pet_img = lv_image_create(s_pet_stage);
    lv_obj_align(s_pet_img, LV_ALIGN_TOP_MID, 0, land ? 0 : 44);

    /* 底部浮层对话气泡（贴底不遮挡大尺寸人物） */
    lv_obj_t *sp = make_pill(card, 22, LV_OPA_90);
    lv_obj_set_style_bg_color(sp, lv_color_hex(0xF1F5F9), 0);
    lv_obj_set_style_border_color(sp, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_border_width(sp, 1, 0);
    lv_obj_align(sp, LV_ALIGN_BOTTOM_MID, 0, -2);

    s_pet_dot = color_dot(sp, 7, COL_BLUE);
    s_pet_say = lv_label_create(sp);
    lv_label_set_text(s_pet_say, "M 摸摸头 · 摇一摇互动");
    lv_obj_set_style_text_font(s_pet_say, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_pet_say, lv_color_hex(COL_TEXT), 0);

    make_page_dots(root, 5);

    desk_link_send_view("pet");
    pet_anim_cb(NULL);
    s_pet_tmr = lv_timer_create(pet_anim_cb, 50, NULL);
    return root;
}

static void pet_app_destroy(void)
{
    if (s_pet_tmr) { lv_timer_delete(s_pet_tmr); s_pet_tmr = NULL; }
    s_pet_stage = s_pet_img = s_pet_dot = s_pet_say = NULL;
    s_pet_cur_slot = -1;
}

static bool pet_app_key(uint8_t mask)
{
    if (mask & KEY_MIDDLE) {
        s_pet_happy_t = 70; /* 3.5 秒摸摸头开心互动 */
        s_pet_var_idx++;
        pet_anim_cb(NULL);
        return true;
    }
    return false;
}

/* ============================================================= 6.5 英语单词 (大字满版双阶段闪卡) */
static lv_obj_t   *s_voc_parent    = NULL;
static lv_obj_t   *s_voc_grp_lbl   = NULL;
static lv_obj_t   *s_voc_phase_pill = NULL;
static lv_obj_t   *s_voc_phase_lbl = NULL;
static lv_obj_t   *s_voc_star_lbl  = NULL;
static lv_obj_t   *s_voc_pause_pill = NULL;
static lv_obj_t   *s_voc_word_box  = NULL;
static lv_obj_t   *s_voc_word_lbl  = NULL;
static lv_obj_t   *s_voc_phon_lbl  = NULL;
static lv_obj_t   *s_voc_mean_lbl  = NULL;
static lv_obj_t   *s_voc_ex_box    = NULL;
static lv_obj_t   *s_voc_ex_en     = NULL;
static lv_obj_t   *s_voc_ex_cn     = NULL;
static lv_obj_t   *s_voc_empty_lbl = NULL;
static lv_obj_t   *s_voc_bar       = NULL;
static lv_timer_t *s_voc_tmr       = NULL;
static uint32_t    s_voc_last_seq  = 0xFFFFFFFF;
static desk_vocab_t s_voc_cur      = {0};

/* 在英文例句中高亮目标单词（不区分大小写，兼容简单词尾变形） */
static void vocab_set_highlighted_example(const char *sent, const char *word, const lv_font_t *font)
{
    if (!s_voc_ex_box) return;
    if (s_voc_ex_en) {
        lv_obj_del(s_voc_ex_en);
        s_voc_ex_en = NULL;
    }

    s_voc_ex_en = lv_spangroup_create(s_voc_ex_box);
    lv_obj_set_width(s_voc_ex_en, lv_pct(100));
    lv_spangroup_set_mode(s_voc_ex_en, LV_SPAN_MODE_BREAK);
    lv_spangroup_set_overflow(s_voc_ex_en, LV_SPAN_OVERFLOW_CLIP);
    lv_spangroup_set_align(s_voc_ex_en, LV_TEXT_ALIGN_LEFT);
    /* 放到例句框顶部（中文翻译之前） */
    lv_obj_move_to_index(s_voc_ex_en, 0);

    size_t slen = sent ? strlen(sent) : 0;
    size_t wlen = word ? strlen(word) : 0;
    /* 若目标词带空格（短语）或长词，尝试整词匹配；忽略首尾空白 */
    while (wlen > 0 && word[wlen - 1] == ' ') wlen--;

    size_t pos = 0;
    while (pos < slen) {
        size_t match_pos = slen;
        size_t match_end = slen;

        if (wlen >= 2) {
            for (size_t i = pos; i + wlen <= slen; ++i) {
                /* 前边界：句首或非字母 */
                if (i > 0 && isalpha((unsigned char)sent[i - 1])) continue;
                /* 不区分大小写比对词干（允许少 1 个末尾 e 用于 -ing/-ed） */
                size_t k = 0;
                while (k < wlen && tolower((unsigned char)sent[i + k]) == tolower((unsigned char)word[k])) k++;
                bool ok = (k == wlen);
                if (!ok && wlen >= 4 && tolower((unsigned char)word[wlen - 1]) == 'e' && k == wlen - 1) {
                    ok = true;
                }
                if (!ok) continue;

                /* 向后吸收最多 4 个字母词尾（如 -s, -es, -ed, -ing, -ly），但不包含标点 */
                size_t end = i + k;
                size_t ext = 0;
                while (end < slen && isalpha((unsigned char)sent[end]) && ext < 4) {
                    end++;
                    ext++;
                }
                /* 后边界必须是非字母 */
                if (end < slen && isalpha((unsigned char)sent[end])) continue;

                match_pos = i;
                match_end = end;
                break;
            }
        }

        if (match_pos > pos) {
            char seg[168];
            size_t n = match_pos - pos;
            if (n >= sizeof(seg)) n = sizeof(seg) - 1;
            memcpy(seg, sent + pos, n);
            seg[n] = '\0';
            lv_span_t *sp = lv_spangroup_new_span(s_voc_ex_en);
            lv_span_set_text(sp, seg);
            lv_style_set_text_font(lv_span_get_style(sp), font);
            lv_style_set_text_color(lv_span_get_style(sp), lv_color_hex(COL_TEXT));
        }

        if (match_pos < slen && match_end > match_pos) {
            char seg[80];
            size_t n = match_end - match_pos;
            if (n >= sizeof(seg)) n = sizeof(seg) - 1;
            memcpy(seg, sent + match_pos, n);
            seg[n] = '\0';
            lv_span_t *sp = lv_spangroup_new_span(s_voc_ex_en);
            lv_span_set_text(sp, seg);
            lv_style_set_text_font(lv_span_get_style(sp), font);
            lv_style_set_text_color(lv_span_get_style(sp), lv_color_hex(COL_BLUE));
            lv_style_set_text_decor(lv_span_get_style(sp), LV_TEXT_DECOR_UNDERLINE);
            pos = match_end;
        } else {
            break;
        }
    }
    lv_spangroup_refr_mode(s_voc_ex_en);
}

static void vocab_render(const desk_vocab_t *v)
{
    if (!s_voc_grp_lbl) return;

    if (!v || !v->valid) {
        lv_label_set_text(s_voc_grp_lbl, "英语学习");
        lv_obj_add_flag(s_voc_word_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_voc_ex_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_voc_empty_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_voc_phase_pill, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_voc_pause_pill, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_voc_star_lbl, "");
        lv_bar_set_value(s_voc_bar, 0, LV_ANIM_OFF);
        return;
    }

    lv_obj_add_flag(s_voc_empty_lbl, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_voc_phase_pill, LV_OBJ_FLAG_HIDDEN);

    char buf[48];
    snprintf(buf, sizeof(buf), "第%u组 %u/%u",
             (unsigned)v->group, (unsigned)v->idx, (unsigned)(v->total ? v->total : 30));
    lv_label_set_text(s_voc_grp_lbl, buf);

    /* 星标显示 */
    int st = v->star;
    if (st < 1) st = 1;
    if (st > 5) st = 5;
    char sbuf[24] = {0};
    for (int i = 0; i < st; ++i) strcat(sbuf, "★");
    lv_label_set_text(s_voc_star_lbl, sbuf);

    /* 暂停状态徽章 */
    if (v->paused) lv_obj_remove_flag(s_voc_pause_pill, LV_OBJ_FLAG_HIDDEN);
    else           lv_obj_add_flag(s_voc_pause_pill, LV_OBJ_FLAG_HIDDEN);

    /* 阶段徽章与进度条色彩 */
    bool is_ex = (v->phase == 1 && v->example_en[0] != '\0');
    lv_label_set_text(s_voc_phase_lbl, is_ex ? "例句" : "单词");
    lv_obj_set_style_bg_color(s_voc_phase_pill, lv_color_hex(is_ex ? COL_ORANGE : COL_EMERALD), 0);
    lv_obj_set_style_bg_color(s_voc_bar, lv_color_hex(is_ex ? COL_ORANGE : COL_EMERALD), LV_PART_INDICATOR);

    if (!is_ex) {
        lv_obj_remove_flag(s_voc_word_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_voc_ex_box, LV_OBJ_FLAG_HIDDEN);

        /* 单词：36px 主字号（按长度自动降到 28 / 22px） */
        size_t wlen = strlen(v->word);
        const lv_font_t *wf = &lv_font_montserrat_36;
        if (ui_is_landscape()) {
            if (wlen > 15) wf = &lv_font_montserrat_22;
            else if (wlen > 10) wf = &lv_font_montserrat_28;
        } else {
            if (wlen > 12) wf = &lv_font_montserrat_22;
            else if (wlen > 8) wf = &lv_font_montserrat_28;
        }
        lv_obj_set_style_text_font(s_voc_word_lbl, wf, 0);
        lv_label_set_text(s_voc_word_lbl, v->word);

        if (v->phonetic[0]) {
            lv_label_set_text(s_voc_phon_lbl, v->phonetic);
            lv_obj_remove_flag(s_voc_phon_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_voc_phon_lbl, LV_OBJ_FLAG_HIDDEN);
        }

        /* 释义：默认 22px 大中文，极长释义降 16px */
        const char *mtxt = v->meaning[0] ? v->meaning : "暂无释义";
        lv_obj_set_style_text_font(s_voc_mean_lbl,
                                   strlen(mtxt) > 90 ? &ui_font_cn_16 : &ui_font_vocab_cn_22, 0);
        lv_label_set_text(s_voc_mean_lbl, mtxt);
    } else {
        lv_obj_add_flag(s_voc_word_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_voc_ex_box, LV_OBJ_FLAG_HIDDEN);

        /* 例句：直接正文中高亮目标单词，按长度自动选 26 / 22 / 16px */
        size_t elen = strlen(v->example_en);
        const lv_font_t *ef = &lv_font_montserrat_26;
        if (ui_is_landscape()) {
            if (elen > 86) ef = &lv_font_montserrat_16;
            else if (elen > 46) ef = &lv_font_montserrat_22;
        } else {
            if (elen > 70) ef = &lv_font_montserrat_16;
            else if (elen > 36) ef = &lv_font_montserrat_22;
        }
        vocab_set_highlighted_example(v->example_en, v->word, ef);

        const char *cn = v->example_cn[0] ? v->example_cn : "";
        lv_obj_set_style_text_font(s_voc_ex_cn,
                                   (elen > 80 || strlen(cn) > 90) ? &ui_font_cn_16 : &ui_font_vocab_cn_22, 0);
        lv_label_set_text(s_voc_ex_cn, cn);
    }
}

static void vocab_tick_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t seq = 0;
    desk_vocab_t v;
    desk_link_get_vocab(&v, &seq);
    if (seq != s_voc_last_seq) {
        s_voc_last_seq = seq;
        s_voc_cur = v;
        vocab_render(&s_voc_cur);
    }

    if (s_voc_bar && s_voc_cur.valid && !s_voc_cur.paused) {
        int64_t now_ms = esp_timer_get_time() / 1000;
        int64_t elapsed = now_ms - s_voc_cur.rx_ms;
        int64_t total_ms = (int64_t)(s_voc_cur.dur_sec > 0 ? s_voc_cur.dur_sec : 6) * 1000;
        if (elapsed < 0) elapsed = 0;
        if (elapsed > total_ms) elapsed = total_ms;
        int pct = (int)((elapsed * 100) / total_ms);
        lv_bar_set_value(s_voc_bar, pct, LV_ANIM_OFF);
    }
}

static lv_obj_t *vocab_create(lv_obj_t *parent)
{
    /* 压缩外层边距，把全部屏幕空间留给大字内容 */
    s_voc_parent = parent;
    lv_obj_set_style_pad_all(parent, 4, 0);

    bool land = ui_is_landscape();
    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* 紧凑顶栏 (20px) */
    lv_obj_t *hdr = lv_obj_create(root);
    lv_obj_set_size(hdr, lv_pct(100), 20);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 2, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    s_voc_grp_lbl = lv_label_create(hdr);
    lv_label_set_text(s_voc_grp_lbl, "英语学习");
    lv_obj_set_style_text_font(s_voc_grp_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_voc_grp_lbl, lv_color_hex(COL_BLUE), 0);

    lv_obj_t *rbox = lv_obj_create(hdr);
    lv_obj_set_size(rbox, LV_SIZE_CONTENT, 20);
    lv_obj_set_style_bg_opa(rbox, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(rbox, 0, 0);
    lv_obj_set_style_pad_all(rbox, 0, 0);
    lv_obj_set_flex_flow(rbox, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(rbox, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(rbox, 5, 0);
    lv_obj_remove_flag(rbox, LV_OBJ_FLAG_SCROLLABLE);

    s_voc_star_lbl = lv_label_create(rbox);
    lv_label_set_text(s_voc_star_lbl, "");
    lv_obj_set_style_text_font(s_voc_star_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_voc_star_lbl, lv_color_hex(0xF59E0B), 0);

    s_voc_pause_pill = lv_obj_create(rbox);
    lv_obj_set_size(s_voc_pause_pill, LV_SIZE_CONTENT, 19);
    lv_obj_set_style_bg_color(s_voc_pause_pill, lv_color_hex(COL_RED), 0);
    lv_obj_set_style_bg_opa(s_voc_pause_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_voc_pause_pill, 0, 0);
    lv_obj_set_style_radius(s_voc_pause_pill, 9, 0);
    lv_obj_set_style_pad_hor(s_voc_pause_pill, 6, 0);
    lv_obj_set_style_pad_ver(s_voc_pause_pill, 0, 0);
    lv_obj_remove_flag(s_voc_pause_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *pl = lv_label_create(s_voc_pause_pill);
    lv_label_set_text(pl, "暂停");
    lv_obj_set_style_text_font(pl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(pl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(pl);
    lv_obj_add_flag(s_voc_pause_pill, LV_OBJ_FLAG_HIDDEN);

    s_voc_phase_pill = lv_obj_create(rbox);
    lv_obj_set_size(s_voc_phase_pill, LV_SIZE_CONTENT, 19);
    lv_obj_set_style_bg_color(s_voc_phase_pill, lv_color_hex(COL_EMERALD), 0);
    lv_obj_set_style_bg_opa(s_voc_phase_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_voc_phase_pill, 0, 0);
    lv_obj_set_style_radius(s_voc_phase_pill, 9, 0);
    lv_obj_set_style_pad_hor(s_voc_phase_pill, 6, 0);
    lv_obj_set_style_pad_ver(s_voc_phase_pill, 0, 0);
    lv_obj_remove_flag(s_voc_phase_pill, LV_OBJ_FLAG_SCROLLABLE);
    s_voc_phase_lbl = lv_label_create(s_voc_phase_pill);
    lv_label_set_text(s_voc_phase_lbl, "单词");
    lv_obj_set_style_text_font(s_voc_phase_lbl, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(s_voc_phase_lbl, lv_color_hex(0xFFFFFF), 0);
    lv_obj_center(s_voc_phase_lbl);

    /* 满版白色毛玻璃主卡片 */
    lv_obj_t *card = glass_card(root, lv_pct(100), land ? 202 : 282, 12, LV_OPA_90);
    lv_obj_set_style_pad_hor(card, 8, 0);
    lv_obj_set_style_pad_ver(card, 6, 0);

    /* 占位空态 */
    s_voc_empty_lbl = lv_label_create(card);
    lv_label_set_text(s_voc_empty_lbl, "等待电脑推送单词...\n请在 PC 伴侣「英语学习」开启");
    lv_obj_set_width(s_voc_empty_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_voc_empty_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_voc_empty_lbl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(s_voc_empty_lbl, lv_color_hex(COL_TEXT_2), 0);
    lv_obj_center(s_voc_empty_lbl);

    /* 阶段 0：单词 + 大音标 + 大释义容器 */
    s_voc_word_box = lv_obj_create(card);
    lv_obj_set_size(s_voc_word_box, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(s_voc_word_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_voc_word_box, 0, 0);
    lv_obj_set_style_pad_all(s_voc_word_box, 0, 0);
    lv_obj_set_flex_flow(s_voc_word_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_voc_word_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_voc_word_box, 6, 0);
    lv_obj_remove_flag(s_voc_word_box, LV_OBJ_FLAG_SCROLLABLE);

    s_voc_word_lbl = lv_label_create(s_voc_word_box);
    lv_label_set_long_mode(s_voc_word_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_voc_word_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_voc_word_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_voc_word_lbl, &lv_font_montserrat_36, 0);
    lv_obj_set_style_text_color(s_voc_word_lbl, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(s_voc_word_lbl, "");

    s_voc_phon_lbl = lv_label_create(s_voc_word_box);
    lv_label_set_long_mode(s_voc_phon_lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_voc_phon_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_voc_phon_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_voc_phon_lbl, &ui_font_ipa_26, 0);
    lv_obj_set_style_text_color(s_voc_phon_lbl, lv_color_hex(COL_BLUE), 0);
    lv_label_set_text(s_voc_phon_lbl, "");
    lv_obj_add_flag(s_voc_phon_lbl, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *sep = lv_obj_create(s_voc_word_box);
    lv_obj_set_size(sep, 72, 2);
    lv_obj_set_style_bg_color(sep, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_bg_opa(sep, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(sep, 0, 0);
    lv_obj_set_style_radius(sep, 1, 0);
    lv_obj_remove_flag(sep, LV_OBJ_FLAG_SCROLLABLE);

    s_voc_mean_lbl = lv_label_create(s_voc_word_box);
    lv_label_set_long_mode(s_voc_mean_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_voc_mean_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_voc_mean_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_voc_mean_lbl, &ui_font_vocab_cn_22, 0);
    lv_obj_set_style_text_color(s_voc_mean_lbl, lv_color_hex(COL_TEXT), 0);
    lv_label_set_text(s_voc_mean_lbl, "");

    /* 阶段 1：例句（内联高亮目标词）+ 大中文翻译容器 */
    s_voc_ex_box = lv_obj_create(card);
    lv_obj_set_size(s_voc_ex_box, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(s_voc_ex_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_voc_ex_box, 0, 0);
    lv_obj_set_style_pad_all(s_voc_ex_box, 0, 0);
    lv_obj_set_flex_flow(s_voc_ex_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_voc_ex_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(s_voc_ex_box, 10, 0);
    lv_obj_remove_flag(s_voc_ex_box, LV_OBJ_FLAG_SCROLLABLE);

    s_voc_ex_cn = lv_label_create(s_voc_ex_box);
    lv_label_set_long_mode(s_voc_ex_cn, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_voc_ex_cn, lv_pct(100));
    lv_obj_set_style_text_font(s_voc_ex_cn, &ui_font_vocab_cn_22, 0);
    lv_obj_set_style_text_color(s_voc_ex_cn, lv_color_hex(COL_TEXT_2), 0);
    lv_label_set_text(s_voc_ex_cn, "");

    /* 底部极简 4px 进度条 */
    s_voc_bar = lv_bar_create(root);
    lv_obj_set_size(s_voc_bar, lv_pct(100), 4);
    lv_bar_set_range(s_voc_bar, 0, 100);
    lv_bar_set_value(s_voc_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_voc_bar, lv_color_hex(0xCBD5E1), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_voc_bar, LV_OPA_60, LV_PART_MAIN);
    lv_obj_set_style_radius(s_voc_bar, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_voc_bar, lv_color_hex(COL_EMERALD), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_voc_bar, 2, LV_PART_INDICATOR);

    s_voc_last_seq = 0xFFFFFFFF;
    desk_link_send_view("vocab");
    vocab_tick_cb(NULL);
    s_voc_tmr = lv_timer_create(vocab_tick_cb, 120, NULL);
    return root;
}

static void vocab_destroy(void)
{
    if (s_voc_tmr) { lv_timer_del(s_voc_tmr); s_voc_tmr = NULL; }
    if (s_voc_parent) {
        lv_obj_set_style_pad_all(s_voc_parent, 10, 0);
        s_voc_parent = NULL;
    }
    s_voc_grp_lbl = s_voc_phase_pill = s_voc_phase_lbl = NULL;
    s_voc_star_lbl = s_voc_pause_pill = NULL;
    s_voc_word_box = s_voc_word_lbl = s_voc_phon_lbl = s_voc_mean_lbl = NULL;
    s_voc_ex_box = s_voc_ex_en = s_voc_ex_cn = NULL;
    s_voc_empty_lbl = s_voc_bar = NULL;
}

static bool vocab_key(uint8_t mask)
{
    if (mask & KEY_LEFT) {
        desk_link_send_vocab_act("prev");
        return true;
    }
    if (mask & KEY_RIGHT) {
        desk_link_send_vocab_act("next");
        return true;
    }
    if (mask & KEY_MIDDLE) {
        s_voc_cur.paused = !s_voc_cur.paused;
        vocab_render(&s_voc_cur);
        desk_link_send_vocab_act("toggle");
        return true;
    }
    return false;
}

/* ============================================================= 6. 设置 (iOS 分组设置) */
#define SET_ROW_CNT 6
static lv_obj_t *s_set_rows[SET_ROW_CNT];
static lv_obj_t *s_set_vals[SET_ROW_CNT];
static lv_obj_t *s_set_sw_bg = NULL;
static lv_obj_t *s_set_sw_kn = NULL;
static int s_set_idx = 0;

static const uint8_t kBlSteps[4] = { 20, 45, 75, 100 };

static void settings_update_visuals(void)
{
    char buf[40];
    if (s_set_vals[0]) {
        snprintf(buf, sizeof(buf), "%s ›", ui_theme_name(ui_get_theme()));
        lv_label_set_text(s_set_vals[0], buf);
    }
    if (s_set_vals[1]) {
        snprintf(buf, sizeof(buf), "%u%% ›", (unsigned)board_backlight_get());
        lv_label_set_text(s_set_vals[1], buf);
    }
    if (s_set_sw_bg && s_set_sw_kn) {
        bool on = ui_get_auto_rotate();
        lv_obj_set_style_bg_color(s_set_sw_bg, lv_color_hex(on ? COL_GREEN : 0xCBD5E1), 0);
        lv_obj_align(s_set_sw_kn, on ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, on ? -2 : 2, 0);
    }
    if (s_set_vals[3]) {
        snprintf(buf, sizeof(buf), "%s ›", ui_startup_mode_name(ui_get_startup_mode()));
        lv_label_set_text(s_set_vals[3], buf);
    }
    if (s_set_vals[4]) {
        static const char *kP[3] = {"25分钟 ›", "45分钟 ›", "5分钟 ›"};
        lv_label_set_text(s_set_vals[4], kP[ui_get_pomo_preset() % 3]);
    }
    if (s_set_vals[5]) {
        snprintf(buf, sizeof(buf), "v%s %s",
                 esp_app_get_description()->version,
                 desk_link_host_online() ? "USB" : "离线");
        lv_label_set_text(s_set_vals[5], buf);
    }

    for (int i = 0; i < SET_ROW_CNT; ++i) {
        if (!s_set_rows[i]) continue;
        bool sel = (i == s_set_idx);
        lv_obj_set_style_bg_color(s_set_rows[i], lv_color_hex(COL_BLUE), 0);
        lv_obj_set_style_bg_opa(s_set_rows[i], sel ? 26 : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_set_rows[i], sel ? 2 : 0, 0);
        lv_obj_set_style_border_color(s_set_rows[i], lv_color_hex(COL_BLUE), 0);
        if (sel) lv_obj_scroll_to_view(s_set_rows[i], LV_ANIM_OFF);
    }
}

static lv_obj_t *settings_create(lv_obj_t *parent)
{
    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_opa(root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    /* 顶栏 */
    lv_obj_t *hdr = lv_obj_create(root);
    lv_obj_set_size(hdr, lv_pct(100), 22);
    lv_obj_set_style_bg_opa(hdr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(hdr, 0, 0);
    lv_obj_set_style_pad_hor(hdr, 4, 0);
    lv_obj_set_style_pad_ver(hdr, 0, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *ttl = lv_label_create(hdr);
    lv_label_set_text(ttl, "系统设置");
    lv_obj_set_style_text_font(ttl, &ui_font_cn_16, 0);
    lv_obj_set_style_text_color(ttl, lv_color_hex(COL_TEXT), 0);

    lv_obj_t *hint = lv_label_create(hdr);
    lv_label_set_text(hint, "返回键回主页");
    lv_obj_set_style_text_font(hint, &ui_font_cn_14, 0);
    lv_obj_set_style_text_color(hint, lv_color_hex(COL_TEXT_2), 0);

    /* iOS 分组圆角列表 */
    lv_obj_t *list = glass_card(root, lv_pct(100), ui_is_landscape() ? 190 : 272, 18, LV_OPA_80);
    lv_obj_set_style_pad_all(list, 6, 0);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 4, 0);

    static const struct {
        const char *name;
        uint32_t icon_col;
        const char *glyph;
    } kItems[SET_ROW_CNT] = {
        { "主题风格", COL_BLUE,   LV_SYMBOL_IMAGE    },
        { "屏幕亮度", COL_ORANGE, LV_SYMBOL_EYE_OPEN },
        { "自动旋转", COL_PURPLE, LV_SYMBOL_REFRESH  },
        { "开机首页", COL_GREEN,  LV_SYMBOL_HOME     },
        { "专注时长", COL_CORAL,  LV_SYMBOL_PLAY     },
        { "设备信息", 0x64748B,   LV_SYMBOL_USB      },
    };

    memset(s_set_rows, 0, sizeof(s_set_rows));
    memset(s_set_vals, 0, sizeof(s_set_vals));
    s_set_sw_bg = s_set_sw_kn = NULL;

    for (int i = 0; i < SET_ROW_CNT; ++i) {
        lv_obj_t *row = lv_obj_create(list);
        lv_obj_set_size(row, lv_pct(100), 38);
        lv_obj_set_style_radius(row, 12, 0);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_style_pad_ver(row, 0, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *lgrp = lv_obj_create(row);
        lv_obj_set_size(lgrp, LV_SIZE_CONTENT, 26);
        lv_obj_set_style_bg_opa(lgrp, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(lgrp, 0, 0);
        lv_obj_set_style_pad_all(lgrp, 0, 0);
        lv_obj_set_flex_flow(lgrp, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(lgrp, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(lgrp, 8, 0);
        lv_obj_remove_flag(lgrp, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *ic = lv_obj_create(lgrp);
        lv_obj_set_size(ic, 24, 24);
        lv_obj_set_style_bg_color(ic, lv_color_hex(kItems[i].icon_col), 0);
        lv_obj_set_style_bg_opa(ic, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(ic, 0, 0);
        lv_obj_set_style_radius(ic, 7, 0);
        lv_obj_set_style_pad_all(ic, 0, 0);
        lv_obj_remove_flag(ic, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *gl = lv_label_create(ic);
        lv_label_set_text(gl, kItems[i].glyph);
        lv_obj_set_style_text_font(gl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(gl, lv_color_hex(0xFFFFFF), 0);
        lv_obj_center(gl);

        lv_obj_t *nm = lv_label_create(lgrp);
        lv_label_set_text(nm, kItems[i].name);
        lv_obj_set_style_text_font(nm, &ui_font_cn_14, 0);
        lv_obj_set_style_text_color(nm, lv_color_hex(COL_TEXT), 0);

        if (i == 2) {
            s_set_sw_bg = lv_obj_create(row);
            lv_obj_set_size(s_set_sw_bg, 38, 22);
            lv_obj_set_style_radius(s_set_sw_bg, 11, 0);
            lv_obj_set_style_border_width(s_set_sw_bg, 0, 0);
            lv_obj_set_style_pad_all(s_set_sw_bg, 0, 0);
            lv_obj_remove_flag(s_set_sw_bg, LV_OBJ_FLAG_SCROLLABLE);

            s_set_sw_kn = lv_obj_create(s_set_sw_bg);
            lv_obj_set_size(s_set_sw_kn, 18, 18);
            lv_obj_set_style_bg_color(s_set_sw_kn, lv_color_hex(0xFFFFFF), 0);
            lv_obj_set_style_bg_opa(s_set_sw_kn, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(s_set_sw_kn, 0, 0);
            lv_obj_set_style_radius(s_set_sw_kn, LV_RADIUS_CIRCLE, 0);
            lv_obj_remove_flag(s_set_sw_kn, LV_OBJ_FLAG_SCROLLABLE);
        } else {
            lv_obj_t *vl = lv_label_create(row);
            lv_label_set_text(vl, "--");
            lv_obj_set_style_text_font(vl, &ui_font_cn_14, 0);
            lv_obj_set_style_text_color(vl, lv_color_hex(i == 0 ? COL_BLUE : COL_TEXT_2), 0);
            s_set_vals[i] = vl;
        }
        s_set_rows[i] = row;
    }

    desk_link_send_view("settings");
    settings_update_visuals();
    return root;
}

static void settings_destroy(void)
{
    memset(s_set_rows, 0, sizeof(s_set_rows));
    memset(s_set_vals, 0, sizeof(s_set_vals));
    s_set_sw_bg = s_set_sw_kn = NULL;
}

static bool settings_key(uint8_t mask)
{
    if (mask & KEY_RIGHT) {
        s_set_idx = (s_set_idx + 1) % SET_ROW_CNT;
        settings_update_visuals();
        return true;
    }
    if (mask & KEY_LEFT) {
        s_set_idx = (s_set_idx + SET_ROW_CNT - 1) % SET_ROW_CNT;
        settings_update_visuals();
        return true;
    }
    if (mask & KEY_MIDDLE) {
        switch (s_set_idx) {
        case 0: {
            ui_theme_t next = (ui_theme_t)(((int)ui_get_theme() + 1) % UI_THEME_COUNT);
            ui_set_theme(next);
            ui_toast(ui_theme_name(next));
            return true;
        }
        case 1: {
            uint8_t cur = board_backlight_get();
            int next_i = 0;
            for (int i = 0; i < 4; ++i) {
                if (cur < kBlSteps[i]) { next_i = i; break; }
            }
            ui_set_brightness_persist(kBlSteps[next_i]);
            break;
        }
        case 2:
            ui_set_auto_rotate(!ui_get_auto_rotate());
            break;
        case 3:
            ui_set_startup_mode((ui_get_startup_mode() + 1) % 3);
            break;
        case 4:
            ui_set_pomo_preset((ui_get_pomo_preset() + 1) % 3);
            break;
        case 5: {
            char tip[48];
            snprintf(tip, sizeof(tip), "角度 %d° · IMU 0x%02X",
                     ui_get_rotation(), (unsigned)board_imu_who_am_i());
            ui_toast(tip);
            break;
        }
        }
        settings_update_visuals();
        return true;
    }
    return true;
}

/* ============================================================= 注册（前 5 项支持上下键循环切换） */
static const app_desc_t kOverview = {
    .id = "overview", .name = "综合", .subtitle = NULL,
    .on_create = overview_create, .on_destroy = overview_destroy, .on_key = NULL,
};
static const app_desc_t kClock = {
    .id = "clock", .name = "时钟", .subtitle = NULL,
    .on_create = clock_create, .on_destroy = clock_destroy, .on_key = NULL,
};
static const app_desc_t kWeather = {
    .id = "weather", .name = "天气", .subtitle = NULL,
    .on_create = weather_create, .on_destroy = weather_destroy, .on_key = NULL,
};
static const app_desc_t kMonitor = {
    .id = "monitor", .name = "监控", .subtitle = NULL,
    .on_create = monitor_create, .on_destroy = monitor_destroy, .on_key = NULL,
};
static const app_desc_t kTimer = {
    .id = "timer", .name = "番茄钟", .subtitle = NULL,
    .on_create = pomo_app_create, .on_destroy = pomo_app_destroy, .on_key = pomo_app_key,
};
static const app_desc_t kPet = {
    .id = "pet", .name = "小宠", .subtitle = NULL,
    .on_create = pet_app_create, .on_destroy = pet_app_destroy, .on_key = pet_app_key,
};
static const app_desc_t kVocab = {
    .id = "vocab", .name = "单词", .subtitle = NULL,
    .on_create = vocab_create, .on_destroy = vocab_destroy, .on_key = vocab_key,
};
static const app_desc_t kSettings = {
    .id = "settings", .name = "设置", .subtitle = NULL,
    .on_create = settings_create, .on_destroy = settings_destroy, .on_key = settings_key,
};

int pet_resolve_notify_slot(const char *anim_name)
{
    static uint32_t s_notify_rr[PET_NOTIFY_CAT_CNT] = {0};
    static uint32_t s_state_rr[PET_STATE_CNT] = {0};
    pet_storage_init();
    if (anim_name && strlen(anim_name) > 3 &&
        anim_name[0] >= '0' && anim_name[0] <= '9' &&
        anim_name[1] >= '0' && anim_name[1] <= '9' && anim_name[2] == '_') anim_name += 3;

    static const struct {
        const char *name;
        int         base;
        pet_mood_t  fb_mood;
        int         fb_var;
    } kNotifyCats[PET_NOTIFY_CAT_CNT] = {
        { "call",      PET_BASE_CALL,      PET_AI,      0 }, /* 来电/会议 -> ai_1 */
        { "confirm",   PET_BASE_CONFIRM,   PET_AI,      1 }, /* 审批/确认 -> ai_2 */
        { "success",   PET_BASE_SUCCESS,   PET_HAPPY,   0 }, /* 成功/完成 -> happy_1 */
        { "alert",     PET_BASE_ALERT,     PET_DIZZY,   0 }, /* 告警/报错 -> dizzy_1 */
        { "water",     PET_BASE_WATER,     PET_IDLE,    0 }, /* 喝水提醒  -> idle_1 */
        { "rest",      PET_BASE_REST,      PET_OFFWORK, 0 }, /* 起身/护眼 -> offwork_1 */
        { "delivery",  PET_BASE_DELIVERY,  PET_OFFWORK, 1 }, /* 外卖/快递 -> offwork_2 */
        { "message",   PET_BASE_MESSAGE,   PET_HAPPY,   1 }, /* 消息/邮件 -> happy_2 */
        { "build",     PET_BASE_BUILD,     PET_CODING,  0 }, /* 构建/运行 -> coding_1 */
        { "celebrate", PET_BASE_CELEBRATE, PET_OFFWORK, 0 }, /* 庆祝/下班 -> offwork_1 */
    };

    if (anim_name && anim_name[0]) {
        /* 1. 匹配 10 大语义通知类别（如 "call" 自动轮播已有变体，或 "call_2" 精准指定） */
        for (int c = 0; c < PET_NOTIFY_CAT_CNT; ++c) {
            size_t n = strlen(kNotifyCats[c].name);
            if (strncmp(anim_name, kNotifyCats[c].name, n) == 0) {
                if (anim_name[n] == '\0') {
                    int avail[PET_NOTIFY_VARIANTS];
                    int cnt = 0;
                    for (int v = 0; v < PET_NOTIFY_VARIANTS; ++v) {
                        if (s_slot_has_file[kNotifyCats[c].base + v]) avail[cnt++] = kNotifyCats[c].base + v;
                    }
                    if (cnt > 0) return avail[(s_notify_rr[c]++) % cnt];
                    return pet_pick_slot(kNotifyCats[c].fb_mood, kNotifyCats[c].fb_var);
                }
                if (strlen(anim_name) == n + 2 && anim_name[n] == '_' &&
                    anim_name[n + 1] >= '1' && anim_name[n + 1] <= '0' + PET_NOTIFY_VARIANTS) {
                    int v = anim_name[n + 1] - '1';
                    int exact = kNotifyCats[c].base + v;
                    if (s_slot_has_file[exact]) return exact;
                    for (int k = 0; k < PET_NOTIFY_VARIANTS; ++k) {
                        if (s_slot_has_file[kNotifyCats[c].base + k]) return kNotifyCats[c].base + k;
                    }
                    return pet_pick_slot(kNotifyCats[c].fb_mood, kNotifyCats[c].fb_var);
                }
            }
        }

        /* 2. 支持直接指定 7 大宠物状态名或具体编号（如 happy / happy_2 / offwork_2） */
        static const struct { const char *name; pet_mood_t m; } kMap[] = {
            { "coding",  PET_CODING  },
            { "idle",    PET_IDLE    },
            { "hot",     PET_HOT     },
            { "ai",      PET_AI      },
            { "offwork", PET_OFFWORK },
            { "happy",   PET_HAPPY   },
            { "dizzy",   PET_DIZZY   },
        };
        for (size_t i = 0; i < sizeof(kMap) / sizeof(kMap[0]); ++i) {
            size_t n = strlen(kMap[i].name);
            if (strncmp(anim_name, kMap[i].name, n) == 0) {
                if (anim_name[n] == '\0') {
                    return pet_pick_slot(kMap[i].m, (int)(s_state_rr[i]++ % PET_VARIANTS_PER_STATE));
                }
                if (strlen(anim_name) == n + 2 && anim_name[n] == '_' &&
                    anim_name[n + 1] >= '1' && anim_name[n + 1] <= '8') {
                    int v = anim_name[n + 1] - '1';
                    int exact = pet_mood_base(kMap[i].m) + v;
                    if (s_slot_has_file[exact]) return exact;
                    return pet_pick_slot(kMap[i].m, v);
                }
            }
        }
        return -1; /* 未知名称交由调用者按事件语义选择，不误映射到 happy */
    }

    /* 未指定 anim 时优先用 success/message，其次当前包 happy_1 */
    for (int v = 0; v < PET_NOTIFY_VARIANTS; ++v) {
        if (s_slot_has_file[PET_BASE_SUCCESS + v]) return PET_BASE_SUCCESS + v;
    }
    return pet_pick_slot(PET_HAPPY, 0);
}

bool pet_load_notify_anim(int slot, const uint16_t **out_frames, uint16_t *out_delays, int *out_cnt)
{
    pet_storage_init();
    s_notify_anim_active = true;
    if (!pet_load_slot_anim(slot) || s_anim_cnt <= 0) {
        s_notify_anim_active = false;
        return false;
    }
    if (out_frames) *out_frames = s_anim_buf;
    if (out_delays) {
        for (int i = 0; i < s_anim_cnt && i < PET_MAX_FRAMES; ++i) out_delays[i] = s_anim_delay[i];
    }
    if (out_cnt) *out_cnt = s_anim_cnt;
    return true;
}

void pet_notify_anim_end(void)
{
    if (!s_notify_anim_active) return;
    s_notify_anim_active = false;
    s_pet_cur_slot = -1; /* 下次 pet_anim_cb 自动重新载入宠物自身槽位 */
}

void ui_apps_register_all(void)
{
    pet_storage_init();
    desk_link_register_apf_ops(PET_UPLOAD_SLOTS, apf_on_begin, apf_on_chunk, apf_on_end, apf_on_reset);
    app_runtime_register(&kOverview);
    app_runtime_register(&kClock);
    app_runtime_register(&kWeather);
    app_runtime_register(&kMonitor);
    app_runtime_register(&kTimer);
    app_runtime_register(&kPet);
    app_runtime_register(&kVocab);
    app_runtime_register(&kSettings);
}
