#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

namespace ui {

enum Page {
    PAGE_OVERVIEW = 0,
    PAGE_REMIND,
    PAGE_MEETING,
    PAGE_BUSY,
    PAGE_CAROUSEL,
    PAGE_PET,
    PAGE_VOCAB,
    PAGE_TEST,
    PAGE_SYSTEM,
    PAGE_COUNT
};

/* 打开（或切换到）设置窗口的指定页 */
void open_settings(int page);

/* 在托盘图标附近弹出快捷面板 */
void show_tray_panel(POINT anchor);

/* 模态缩略图动画选择器：选中返回 true 并写入 out_value（如 "coding" 或 "coding_3"） */
bool pick_animation(HWND owner, const std::string& current, std::string& out_value);

/* 设置窗口打开时配置被外部改动（托盘面板、reload），让界面重新读取 */
void notify_config_changed();

/* 系统主题/DPI 变化 */
void on_system_theme_changed();

/* 主消息循环里调用：设置窗口存在时让 Tab/Esc 等对话框按键生效，返回 true 表示已处理 */
bool pre_translate(MSG* m);

} // namespace ui
