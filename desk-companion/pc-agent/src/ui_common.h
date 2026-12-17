#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>
#include <vector>

namespace ui {

struct Theme {
    bool dark = false;
    COLORREF bg, side, panel, text, sub, line, accent, accent_hot, accent_text, ctrl, ctrl_line, good, bad;
};
void refresh_theme();
const Theme& theme();

UINT dpi_of(HWND h);
inline int px(int v, UINT dpi) { return MulDiv(v, static_cast<int>(dpi), 96); }

struct Fonts {
    HFONT body = nullptr, bold = nullptr, title = nullptr, small = nullptr;
    UINT dpi = 0;
};
void make_fonts(Fonts& f, UINT dpi);
void free_fonts(Fonts& f);

void set_dark_titlebar(HWND h, bool dark);

/* 本机原生 COMBOBOX 每个创建要 60~220ms，因此所有选择类控件都是自绘按钮 + 弹出菜单/选择器 */
enum class Kind { Toggle, Chip, Dropdown, AnimPick, Button, ButtonPrimary, Nav };

struct DropItem {
    std::string value;
    std::wstring label;
};

HWND make_owner_ctrl(HWND parent, Kind kind, int id, const std::wstring& text, int x, int y, int w, int h, HFONT font);

bool toggle_get(HWND h);
void toggle_set(HWND h, bool on);

void drop_set_items(HWND h, std::vector<DropItem> items);
void drop_select(HWND h, const std::string& value);
std::string drop_value(HWND h);

void anim_set(HWND h, const std::string& value);
std::string anim_value(HWND h);

void nav_set_selected(HWND h, bool selected);

/* 控件被点击：开关/标签翻转，下拉弹出菜单；返回值表示取值是否改变 */
bool handle_click(HWND h);
Kind kind_of(HWND h, bool* known);

void draw_item(const DRAWITEMSTRUCT* dis, const Fonts& fonts);
void forget_children(HWND parent);

/* 把工作线程的英文状态文本转成界面显示用的中文 */
std::wstring status_zh(const std::string& s);

/* 窗口关闭后整理内存：压缩进程堆并把不用的页还给系统（Windows 载入中文字体、输入法等会推高工作集） */
void trim_memory();

/* WM_CTLCOLOR* 使用的画刷（按当前主题） */
HBRUSH brush_panel();
HBRUSH brush_side();
HBRUSH brush_ctrl();

/* 动画分类（与固件 17 个动画组一致） */
struct AnimCat {
    const char* id;
    const wchar_t* label;
    int variants;
};
const std::vector<AnimCat>& anim_categories();
std::wstring anim_label(const std::string& value);

} // namespace ui
