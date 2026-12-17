#include "ui_common.h"

#include <algorithm>
#include <unordered_map>

namespace ui {

namespace {

struct Meta {
    Kind kind = Kind::Button;
    bool on = false;
    bool selected = false;
    std::wstring text;
    std::vector<DropItem> items;
    std::string value;
};
std::unordered_map<HWND, Meta> g_meta;

Theme g_theme;
bool g_theme_ready = false;
HBRUSH g_br_panel = nullptr, g_br_side = nullptr, g_br_ctrl = nullptr;

bool system_uses_dark() {
    DWORD v = 1, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS) {
        return false;
    }
    return v == 0;
}

void fill_round(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF line) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, line);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void fill_ellipse(HDC dc, int cx, int cy, int rad, COLORREF fill) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, fill);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    Ellipse(dc, cx - rad, cy - rad, cx + rad, cy + rad);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void draw_text(HDC dc, const std::wstring& t, RECT r, COLORREF col, UINT flags) {
    SetTextColor(dc, col);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t.c_str(), -1, &r, flags | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
}

void draw_chevron(HDC dc, const RECT& r, COLORREF col, UINT dpi) {
    int cx = r.right - px(16, dpi), cy = (r.top + r.bottom) / 2;
    int s = px(4, dpi);
    POINT pts[3] = {{cx - s, cy - s / 2}, {cx + s, cy - s / 2}, {cx, cy + s / 2 + 1}};
    HBRUSH br = CreateSolidBrush(col);
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    Polygon(dc, pts, 3);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

} // namespace

void refresh_theme() {
    Theme t;
    t.dark = system_uses_dark();
    if (t.dark) {
        t.bg = RGB(32, 32, 32);      t.side = RGB(26, 26, 28);   t.panel = RGB(40, 40, 42);
        t.text = RGB(240, 240, 240); t.sub = RGB(160, 160, 166); t.line = RGB(62, 62, 66);
        t.accent = RGB(14, 165, 233); t.accent_hot = RGB(56, 189, 248); t.accent_text = RGB(255, 255, 255);
        t.ctrl = RGB(52, 52, 56);    t.ctrl_line = RGB(84, 84, 90);
        t.good = RGB(74, 222, 128);  t.bad = RGB(248, 113, 113);
    } else {
        t.bg = RGB(243, 244, 246);   t.side = RGB(236, 238, 242); t.panel = RGB(255, 255, 255);
        t.text = RGB(28, 32, 40);    t.sub = RGB(110, 118, 130); t.line = RGB(226, 229, 234);
        t.accent = RGB(37, 99, 235); t.accent_hot = RGB(29, 78, 216); t.accent_text = RGB(255, 255, 255);
        t.ctrl = RGB(246, 247, 249); t.ctrl_line = RGB(208, 213, 221);
        t.good = RGB(22, 163, 74);   t.bad = RGB(220, 38, 38);
    }
    g_theme = t;
    g_theme_ready = true;
    if (g_br_panel) DeleteObject(g_br_panel);
    if (g_br_side) DeleteObject(g_br_side);
    if (g_br_ctrl) DeleteObject(g_br_ctrl);
    g_br_panel = CreateSolidBrush(t.panel);
    g_br_side = CreateSolidBrush(t.side);
    g_br_ctrl = CreateSolidBrush(t.ctrl);
}

const Theme& theme() {
    if (!g_theme_ready) refresh_theme();
    return g_theme;
}

std::wstring status_zh(const std::string& s) {
    auto to_w = [](const std::string& u) {
        int n = MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 1) MultiByteToWideChar(CP_UTF8, 0, u.c_str(), -1, w.data(), n);
        return w;
    };
    auto starts = [&](const char* p) { return s.rfind(p, 0) == 0; };
    if (starts("Connected: ")) return L"已连接  " + to_w(s.substr(11));
    if (starts("Searching")) return L"正在寻找 box…";
    if (starts("Paused")) return L"已暂停（串口已释放，可刷写固件）";
    if (starts("PC Locked")) return L"PC 已锁屏，box 已息屏";
    if (starts("Disconnected")) return L"连接已断开，正在重试…";
    if (starts("Switching pet pack")) return L"正在切换宠物包…";
    if (starts("Appending pet pack")) return L"正在同步宠物包…";
    return to_w(s);
}

void trim_memory() {
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

HBRUSH brush_panel() { theme(); return g_br_panel; }
HBRUSH brush_side() { theme(); return g_br_side; }
HBRUSH brush_ctrl() { theme(); return g_br_ctrl; }

UINT dpi_of(HWND h) {
    using Fn = UINT(WINAPI*)(HWND);
    static Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
    if (fn && h) {
        UINT d = fn(h);
        if (d) return d;
    }
    HDC dc = GetDC(nullptr);
    UINT d = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
    ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

void make_fonts(Fonts& f, UINT dpi) {
    free_fonts(f);
    auto mk = [&](int h, int weight) {
        return CreateFontW(-px(h, dpi), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    };
    f.body = mk(14, FW_NORMAL);
    f.bold = mk(14, FW_SEMIBOLD);
    f.title = mk(22, FW_SEMIBOLD);
    f.small = mk(12, FW_NORMAL);
    f.dpi = dpi;
}

void free_fonts(Fonts& f) {
    for (HFONT* h : {&f.body, &f.bold, &f.title, &f.small}) {
        if (*h) { DeleteObject(*h); *h = nullptr; }
    }
}

void set_dark_titlebar(HWND h, bool dark) {
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    if (!dwm) return;
    Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
    if (fn) {
        BOOL v = dark ? TRUE : FALSE;
        fn(h, 20, &v, sizeof(v)); /* DWMWA_USE_IMMERSIVE_DARK_MODE */
    }
    FreeLibrary(dwm);
}

HWND make_owner_ctrl(HWND parent, Kind kind, int id, const std::wstring& text, int x, int y, int w, int h, HFONT font) {
    HWND c = CreateWindowW(L"BUTTON", text.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                           x, y, w, h, parent, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), GetModuleHandleW(nullptr), nullptr);
    if (!c) return nullptr;
    SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    Meta m;
    m.kind = kind;
    m.text = text;
    g_meta[c] = std::move(m);
    return c;
}

bool toggle_get(HWND h) {
    auto it = g_meta.find(h);
    return it != g_meta.end() && it->second.on;
}

void toggle_set(HWND h, bool on) {
    auto it = g_meta.find(h);
    if (it == g_meta.end() || it->second.on == on) return;
    it->second.on = on;
    InvalidateRect(h, nullptr, FALSE);
}

void drop_set_items(HWND h, std::vector<DropItem> items) {
    auto it = g_meta.find(h);
    if (it == g_meta.end()) return;
    it->second.items = std::move(items);
    InvalidateRect(h, nullptr, FALSE);
}

void drop_select(HWND h, const std::string& value) {
    auto it = g_meta.find(h);
    if (it == g_meta.end()) return;
    it->second.value = value;
    InvalidateRect(h, nullptr, FALSE);
}

std::string drop_value(HWND h) {
    auto it = g_meta.find(h);
    return it == g_meta.end() ? std::string() : it->second.value;
}

void anim_set(HWND h, const std::string& value) { drop_select(h, value); }
std::string anim_value(HWND h) { return drop_value(h); }

void nav_set_selected(HWND h, bool selected) {
    auto it = g_meta.find(h);
    if (it == g_meta.end() || it->second.selected == selected) return;
    it->second.selected = selected;
    InvalidateRect(h, nullptr, FALSE);
}

Kind kind_of(HWND h, bool* known) {
    auto it = g_meta.find(h);
    if (known) *known = it != g_meta.end();
    return it == g_meta.end() ? Kind::Button : it->second.kind;
}

bool handle_click(HWND h) {
    auto it = g_meta.find(h);
    if (it == g_meta.end()) return false;
    Meta& m = it->second;
    switch (m.kind) {
    case Kind::Toggle:
    case Kind::Chip:
        m.on = !m.on;
        InvalidateRect(h, nullptr, FALSE);
        return true;
    case Kind::Dropdown: {
        HMENU menu = CreatePopupMenu();
        if (!menu) return false;
        for (size_t i = 0; i < m.items.size(); ++i) {
            AppendMenuW(menu, MF_STRING | (m.items[i].value == m.value ? MF_CHECKED : MF_UNCHECKED), i + 1, m.items[i].label.c_str());
        }
        RECT rc{};
        GetWindowRect(h, &rc);
        HWND owner = GetParent(h);
        SetForegroundWindow(owner);
        int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rc.left, rc.bottom + 2, 0, owner, nullptr);
        DestroyMenu(menu);
        if (cmd > 0 && cmd <= static_cast<int>(m.items.size()) && m.items[cmd - 1].value != m.value) {
            m.value = m.items[cmd - 1].value;
            InvalidateRect(h, nullptr, FALSE);
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}

void forget_children(HWND parent) {
    for (auto it = g_meta.begin(); it != g_meta.end();) {
        if (!IsWindow(it->first) || GetParent(it->first) == parent) it = g_meta.erase(it);
        else ++it;
    }
}

void draw_item(const DRAWITEMSTRUCT* dis, const Fonts& fonts) {
    auto it = g_meta.find(dis->hwndItem);
    if (it == g_meta.end()) return;
    const Meta& m = it->second;
    const Theme& t = theme();
    HDC dc = dis->hDC;
    RECT r = dis->rcItem;
    UINT dpi = dpi_of(dis->hwndItem);
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool focus = (dis->itemState & ODS_FOCUS) != 0;
    HGDIOBJ old_font = SelectObject(dc, fonts.body);

    /* 先用父窗口底色擦除，避免圆角外露出系统灰 */
    COLORREF under = (m.kind == Kind::Nav) ? t.side : t.panel;
    HBRUSH ub = CreateSolidBrush(under);
    FillRect(dc, &r, ub);
    DeleteObject(ub);

    int pad = px(10, dpi);
    int radius = px(10, dpi);
    switch (m.kind) {
    case Kind::Toggle: {
        int tw = px(40, dpi), th = px(22, dpi);
        RECT tr{r.left + 1, (r.top + r.bottom - th) / 2, r.left + 1 + tw, (r.top + r.bottom - th) / 2 + th};
        fill_round(dc, tr, th, m.on ? t.accent : t.ctrl_line, m.on ? t.accent : t.ctrl_line);
        int kr = th / 2 - px(3, dpi);
        int cx = m.on ? tr.right - th / 2 : tr.left + th / 2;
        fill_ellipse(dc, cx, (tr.top + tr.bottom) / 2, kr, RGB(255, 255, 255));
        if (focus) {
            RECT fr = tr;
            InflateRect(&fr, 2, 2);
            DrawFocusRect(dc, &fr);
        }
        break;
    }
    case Kind::Chip: {
        fill_round(dc, r, r.bottom - r.top, m.on ? t.accent : t.ctrl, m.on ? t.accent : t.ctrl_line);
        draw_text(dc, m.text, r, m.on ? t.accent_text : t.text, DT_CENTER);
        break;
    }
    case Kind::Dropdown:
    case Kind::AnimPick: {
        fill_round(dc, r, radius, pressed ? t.ctrl_line : t.ctrl, t.ctrl_line);
        std::wstring label;
        if (m.kind == Kind::AnimPick) {
            label = anim_label(m.value);
        } else {
            for (const auto& i : m.items) if (i.value == m.value) { label = i.label; break; }
        }
        RECT tr = r;
        tr.left += pad;
        tr.right -= px(26, dpi);
        draw_text(dc, label, tr, t.text, DT_LEFT | DT_END_ELLIPSIS);
        draw_chevron(dc, r, t.sub, dpi);
        break;
    }
    case Kind::Button:
        fill_round(dc, r, radius, pressed ? t.ctrl_line : t.ctrl, t.ctrl_line);
        draw_text(dc, m.text, r, t.text, DT_CENTER);
        break;
    case Kind::ButtonPrimary:
        fill_round(dc, r, radius, pressed ? t.accent_hot : t.accent, t.accent);
        draw_text(dc, m.text, r, t.accent_text, DT_CENTER);
        break;
    case Kind::Nav: {
        if (m.selected) {
            RECT sr = r;
            InflateRect(&sr, -px(8, dpi), -px(2, dpi));
            fill_round(dc, sr, radius, t.panel, t.panel);
            RECT bar{sr.left, sr.top + px(9, dpi), sr.left + px(3, dpi), sr.bottom - px(9, dpi)};
            HBRUSH ab = CreateSolidBrush(t.accent);
            FillRect(dc, &bar, ab);
            DeleteObject(ab);
        }
        RECT tr = r;
        tr.left += px(26, dpi);
        SelectObject(dc, m.selected ? fonts.bold : fonts.body);
        draw_text(dc, m.text, tr, m.selected ? t.text : t.sub, DT_LEFT);
        break;
    }
    }
    if (focus && m.kind != Kind::Toggle && m.kind != Kind::Nav) {
        RECT fr = r;
        InflateRect(&fr, -px(3, dpi), -px(3, dpi));
        DrawFocusRect(dc, &fr);
    }
    SelectObject(dc, old_font);
}

const std::vector<AnimCat>& anim_categories() {
    static const std::vector<AnimCat> cats = {
        {"water", L"喝水提醒", 4},      {"rest", L"起身/拉伸/充电", 4}, {"message", L"消息/信封", 4},
        {"celebrate", L"听歌/庆祝", 4}, {"call", L"来电/会议", 4},      {"confirm", L"审批/确认", 4},
        {"success", L"任务成功", 4},    {"alert", L"紧急告警", 4},      {"delivery", L"外卖/快递", 4},
        {"build", L"编译/构建", 4},     {"happy", L"开心", 8},          {"ai", L"AI 打气", 8},
        {"offwork", L"下班", 8},        {"hot", L"过热", 8},            {"dizzy", L"眩晕", 8},
        {"coding", L"搬砖", 8},         {"idle", L"发呆", 8},
    };
    return cats;
}

std::wstring anim_label(const std::string& value) {
    std::string cat = value;
    int variant = 0;
    auto us = value.find('_');
    if (us != std::string::npos && us + 1 < value.size()) {
        cat = value.substr(0, us);
        variant = value[us + 1] - '0';
    }
    for (const auto& c : anim_categories()) {
        if (cat == c.id) {
            std::wstring s = c.label;
            s += variant > 0 ? L" · 第 " + std::to_wstring(variant) + L" 套" : L" · 整组轮播";
            return s;
        }
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, w.data(), n);
    return w;
}

} // namespace ui
