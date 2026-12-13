#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 起 LVGL 移植 + 桌面。必须在 board_init() 之后、ui_task 里调用 */
esp_err_t ui_init(void);

/* 创建 ui_task（core1，LVGL 独占）；main 里调一次 */
esp_err_t ui_start_task(void);

/* 应用容器（应用在自己的 on_create 里往这里画） */
lv_obj_t *ui_app_layer(void);

/* 回到 Home（安卓 6 图标主界面） */
void ui_go_home(void);

/* 打开指定索引或 ID 的应用，或在内容应用间切换 (+1/-1) */
bool ui_launch_app(int idx);
bool ui_launch_app_by_id(const char *id);
void ui_switch_content_app(int delta);

/* 重画桌面图标 */
void ui_launcher_refresh(void);

/* 底部飘一条胶囊提示 */
void ui_toast(const char *msg);

/* 横竖屏状态与旋转控制（0/90/180/270） */
bool ui_is_landscape(void);
int  ui_get_width(void);
int  ui_get_height(void);
int  ui_get_rotation(void);
void ui_set_rotation(int deg);

/* 主题系统（0=Sky Glass, 1=Warm Dawn, 2=Glacier Frost） */
typedef enum {
    UI_THEME_SKY_GLASS = 0,
    UI_THEME_WARM_DAWN = 1,
    UI_THEME_GLACIER_FROST = 2,
    UI_THEME_COUNT = 3,
} ui_theme_t;

ui_theme_t  ui_get_theme(void);
const char *ui_theme_name(ui_theme_t theme);
void        ui_set_theme(ui_theme_t theme);
const lv_image_dsc_t *ui_get_wallpaper_dsc(void);

/* 持久化设置项（供 Settings 页面读写） */
bool ui_get_auto_rotate(void);
void ui_set_auto_rotate(bool enable);

/* 0=Overview(综合页), 1=Home(图标桌面), 2=Clock(大时钟) */
int         ui_get_startup_mode(void);
const char *ui_startup_mode_name(int mode);
void        ui_set_startup_mode(int mode);

/* 0=25m, 1=45m, 2=5m */
int  ui_get_pomo_preset(void);
void ui_set_pomo_preset(int preset);

/* 设置并持久化背光亮度 */
void ui_set_brightness_persist(uint8_t percent);

#ifdef __cplusplus
}
#endif
