#include <algorithm>
#include <cstdio>

#include "app_state.h"
#include "ui_api.h"
#include "ui_common.h"

namespace ui {

namespace {

enum : int {
    ID_TP_PAUSE = 4001,
    ID_TP_CAROUSEL,
    ID_TP_BUSY,
    ID_TP_SETTINGS,
    ID_TP_TEST,
    ID_TP_EXIT,
};
constexpr UINT_PTR IDT_TP_LIVE = 1;
constexpr int kW = 300, kH = 350;

struct Panel {
    HWND hwnd = nullptr;
    Fonts fonts;
    UINT dpi = 96;
    HWND t_pause = nullptr, t_carousel = nullptr, t_busy = nullptr;
    bool loading = false;
};
Panel* P = nullptr;
ULONGLONG g_closed_at = 0;

int S(int v) { return px(v, P ? P->dpi : 96); }

void sync_toggles() {
    if (!P) return;
    AgentConfig c;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        c = g_cfg;
    }
    toggle_set(P->t_pause, g_paused.load());
    toggle_set(P->t_carousel, c.carousel_enable);
    toggle_set(P->t_busy, c.busy_enable);
}

void paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(P->hwnd, &ps);
    const Theme& t = theme();
    RECT cr{};
    GetClientRect(P->hwnd, &cr);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);
    HBRUSH bg = CreateSolidBrush(t.panel);
    FillRect(mem, &cr, bg);
    DeleteObject(bg);
    SetBkMode(mem, TRANSPARENT);

    SelectObject(mem, P->fonts.title);
    SetTextColor(mem, t.text);
    RECT tr{S(20), S(14), cr.right - S(20), S(46)};
    DrawTextW(mem, L"AIBOX 伴侣", -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    std::string status;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        status = g_status_text;
    }
    bool paused = g_paused.load();
    COLORREF dot = paused ? RGB(234, 179, 8) : (g_live_connected.load() ? t.good : t.bad);
    HBRUSH db = CreateSolidBrush(dot);
    HPEN dp = CreatePen(PS_SOLID, 1, dot);
    HGDIOBJ ob = SelectObject(mem, db);
    HGDIOBJ op = SelectObject(mem, dp);
    Ellipse(mem, S(20), S(56), S(30), S(66));
    SelectObject(mem, ob);
    SelectObject(mem, op);
    DeleteObject(db);
    DeleteObject(dp);
    SelectObject(mem, P->fonts.small);
    SetTextColor(mem, t.sub);
    RECT sr{S(38), S(50), cr.right - S(16), S(72)};
    DrawTextW(mem, status_zh(status).c_str(), -1, &sr, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    int kps10 = g_live_kps10.load();
    wchar_t live[96];
    swprintf(live, 96, L"键鼠 %d.%d 次/秒  ·  CPU %d%%", kps10 / 10, kps10 % 10, g_live_cpu.load());
    RECT lr{S(20), S(72), cr.right - S(16), S(94)};
    DrawTextW(mem, live, -1, &lr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    HPEN line = CreatePen(PS_SOLID, 1, t.line);
    HGDIOBJ ol = SelectObject(mem, line);
    MoveToEx(mem, S(16), S(104), nullptr);
    LineTo(mem, cr.right - S(16), S(104));
    SelectObject(mem, ol);
    DeleteObject(line);

    SelectObject(mem, P->fonts.body);
    SetTextColor(mem, t.text);
    const wchar_t* labels[3] = {L"暂停串口（刷机模式）", L"box 页面轮播", L"疯狂工作宠物"};
    for (int i = 0; i < 3; ++i) {
        RECT r{S(20), S(112 + i * 44), cr.right - S(80), S(112 + i * 44 + 40)};
        DrawTextW(mem, labels[i], -1, &r, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }

    BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(P->hwnd, &ps);
}

void toggle_config(bool carousel) {
    AgentConfig c;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        c = g_cfg;
    }
    if (carousel) c.carousel_enable = toggle_get(P->t_carousel);
    else c.busy_enable = toggle_get(P->t_busy);
    push_cfg(c);
    notify_config_changed();
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!P) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint();
        return 0;
    case WM_DRAWITEM:
        draw_item(reinterpret_cast<const DRAWITEMSTRUCT*>(lp), P->fonts);
        return TRUE;
    case WM_TIMER:
        sync_toggles();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_COMMAND: {
        if (HIWORD(wp) != BN_CLICKED) return 0;
        HWND ctl = reinterpret_cast<HWND>(lp);
        switch (LOWORD(wp)) {
        case ID_TP_PAUSE:
            if (handle_click(ctl)) { g_paused.store(toggle_get(ctl)); InvalidateRect(hwnd, nullptr, FALSE); }
            break;
        case ID_TP_CAROUSEL:
            if (handle_click(ctl)) toggle_config(true);
            break;
        case ID_TP_BUSY:
            if (handle_click(ctl)) toggle_config(false);
            break;
        case ID_TP_SETTINGS:
            DestroyWindow(hwnd);
            open_settings(PAGE_OVERVIEW);
            break;
        case ID_TP_TEST:
            DestroyWindow(hwnd);
            open_settings(PAGE_TEST);
            break;
        case ID_TP_EXIT:
            DestroyWindow(hwnd);
            PostMessageW(g_hwnd, WM_COMMAND, CMD_EXIT, 0);
            break;
        }
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) DestroyWindow(hwnd);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, IDT_TP_LIVE);
        forget_children(hwnd);
        free_fonts(P->fonts);
        g_closed_at = GetTickCount64();
        P->hwnd = nullptr;
        P = nullptr;
        trim_memory();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void show_tray_panel(POINT anchor) {
    if (P) return;
    /* 点击托盘图标会让面板先失活关闭；紧接着的这次点击视为「再点一次收起」 */
    if (GetTickCount64() - g_closed_at < 300) return;

    static Panel panel;
    panel = Panel{};
    P = &panel;

    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hinst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"AIBOXTrayPanel";
        RegisterClassW(&wc);
        registered = true;
    }
    refresh_theme();

    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    UINT dpi = 96;
    {
        using Fn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        HMODULE sh = LoadLibraryW(L"shcore.dll");
        if (sh) {
            Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(sh, "GetDpiForMonitor")));
            UINT dx = 96, dy = 96;
            if (fn && SUCCEEDED(fn(mon, 0, &dx, &dy))) dpi = dx;
            FreeLibrary(sh);
        }
    }
    panel.dpi = dpi;
    make_fonts(panel.fonts, dpi);

    int w = S(kW), h = S(kH);
    int x = std::clamp(static_cast<int>(anchor.x) - w / 2, static_cast<int>(mi.rcWork.left) + S(8), static_cast<int>(mi.rcWork.right) - w - S(8));
    bool above = anchor.y > (mi.rcWork.top + mi.rcWork.bottom) / 2;
    int y = above ? anchor.y - h - S(12) : anchor.y + S(12);
    y = std::clamp(y, static_cast<int>(mi.rcWork.top) + S(8), static_cast<int>(mi.rcWork.bottom) - h - S(8));

    panel.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"AIBOXTrayPanel", L"AIBOX", WS_POPUP | WS_BORDER | WS_CLIPCHILDREN,
                                 x, y, w, h, nullptr, nullptr, g_hinst, nullptr);
    if (!panel.hwnd) {
        free_fonts(panel.fonts);
        P = nullptr;
        return;
    }
    set_dark_titlebar(panel.hwnd, theme().dark);
    RECT crc{};
    GetClientRect(panel.hwnd, &crc);
    int cw = crc.right;
    int tx = cw - S(20) - S(44);
    panel.t_pause = make_owner_ctrl(panel.hwnd, Kind::Toggle, ID_TP_PAUSE, L"", tx, S(112 + 0 * 44 + 8), S(44), S(24), panel.fonts.body);
    panel.t_carousel = make_owner_ctrl(panel.hwnd, Kind::Toggle, ID_TP_CAROUSEL, L"", tx, S(112 + 1 * 44 + 8), S(44), S(24), panel.fonts.body);
    panel.t_busy = make_owner_ctrl(panel.hwnd, Kind::Toggle, ID_TP_BUSY, L"", tx, S(112 + 2 * 44 + 8), S(44), S(24), panel.fonts.body);
    make_owner_ctrl(panel.hwnd, Kind::ButtonPrimary, ID_TP_SETTINGS, L"打开设置", S(20), S(256), cw - S(40), S(36), panel.fonts.body);
    int half = (cw - S(40) - S(10)) / 2;
    make_owner_ctrl(panel.hwnd, Kind::Button, ID_TP_TEST, L"测试通知", S(20), S(300), half, S(34), panel.fonts.body);
    make_owner_ctrl(panel.hwnd, Kind::Button, ID_TP_EXIT, L"退出", S(20) + half + S(10), S(300), half, S(34), panel.fonts.body);
    sync_toggles();
    SetTimer(panel.hwnd, IDT_TP_LIVE, 1000, nullptr);
    ShowWindow(panel.hwnd, SW_SHOW);
    SetForegroundWindow(panel.hwnd);
}

} // namespace ui
