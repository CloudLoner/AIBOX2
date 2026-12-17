#include <algorithm>
#include <atomic>
#include <cctype>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "app_state.h"
#include "ui_api.h"
#include "ui_common.h"

namespace ui {

namespace {

constexpr UINT WM_THUMB_READY = WM_APP + 1;

struct Tile {
    std::string value;
    std::wstring label;
    std::string thumb_key;
    bool group = false;
    RECT rc{};
};
struct Header {
    std::wstring text;
    int y = 0;
};

struct Picker {
    HWND hwnd = nullptr;
    Fonts fonts;
    UINT dpi = 96;
    std::vector<Tile> tiles;
    std::vector<Header> headers;
    std::map<std::string, HBITMAP> thumbs;
    std::mutex mtx;
    std::string current, result;
    bool done = false, picked = false;
    int scroll = 0, content_h = 0, hover = -1;
    bool tracking = false;
    std::thread loader;
    std::atomic<bool> stop{false};
    std::string dir;
    std::vector<std::pair<std::string, std::string>> files; /* stem -> 完整路径(utf8) */
};
Picker* P = nullptr;

constexpr int kW = 640, kH = 560, kHeaderH = 64, kTileW = 104, kTileH = 112, kGap = 10, kPadX = 22, kThumbW = 88, kThumbH = 72;

int S(int v) { return px(v, P->dpi); }

std::string strip_prefix(std::string stem) {
    if (stem.size() > 3 && std::isdigit(static_cast<unsigned char>(stem[0])) &&
        std::isdigit(static_cast<unsigned char>(stem[1])) && stem[2] == '_') {
        stem.erase(0, 3);
    }
    return stem;
}

void scan_files() {
    P->dir = resolve_pet_dir("", false);
    WIN32_FIND_DATAW ffd{};
    HANDLE hf = FindFirstFileW(utf8_to_wide(P->dir + "\\*.*").c_str(), &ffd);
    if (hf == INVALID_HANDLE_VALUE) return;
    do {
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string fn = wide_to_utf8(ffd.cFileName);
        auto dot = fn.find_last_of('.');
        if (dot == std::string::npos) continue;
        std::string ext = fn.substr(dot + 1);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != "gif" && ext != "png" && ext != "jpg" && ext != "jpeg" && ext != "bmp") continue;
        std::string stem = fn.substr(0, dot);
        for (char& c : stem) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        P->files.emplace_back(strip_prefix(stem), P->dir + "\\" + fn);
    } while (FindNextFileW(hf, &ffd));
    FindClose(hf);
}

bool has_file(const std::string& stem) {
    for (const auto& f : P->files) if (f.first == stem) return true;
    return false;
}

void build_tiles() {
    P->tiles.clear();
    P->headers.clear();
    for (const auto& cat : anim_categories()) {
        std::string id = cat.id;
        Header h;
        h.text = cat.label;
        P->headers.push_back(h);
        Tile g;
        g.value = id;
        g.label = L"整组轮播";
        g.group = true;
        g.thumb_key = has_file(id + "_1") ? id + "_1" : id;
        P->tiles.push_back(g);
        for (int v = 1; v <= cat.variants; ++v) {
            std::string stem = id + "_" + std::to_string(v);
            if (!has_file(stem)) continue;
            Tile t;
            t.value = stem;
            t.label = L"第 " + std::to_wstring(v) + L" 套";
            t.thumb_key = stem;
            P->tiles.push_back(t);
        }
    }
}

/* 排版：返回内容总高度，并填好每个磁贴/标题的位置（滚动前坐标） */
void layout() {
    RECT cr{};
    GetClientRect(P->hwnd, &cr);
    int avail = cr.right - 2 * S(kPadX);
    int cols = std::max(1, (avail + S(kGap)) / (S(kTileW) + S(kGap)));
    int y = S(kHeaderH) + S(8);
    size_t ti = 0, hi = 0;
    for (const auto& cat : anim_categories()) {
        P->headers[hi].y = y;
        ++hi;
        y += S(30);
        std::string id = cat.id;
        int col = 0;
        while (ti < P->tiles.size()) {
            const Tile& t = P->tiles[ti];
            std::string base = t.value;
            auto us = base.find('_');
            if (us != std::string::npos) base = base.substr(0, us);
            if (base != id) break;
            int x = S(kPadX) + col * (S(kTileW) + S(kGap));
            P->tiles[ti].rc = RECT{x, y, x + S(kTileW), y + S(kTileH)};
            ++ti;
            if (++col >= cols) { col = 0; y += S(kTileH) + S(kGap); }
        }
        if (col != 0) y += S(kTileH) + S(kGap);
        y += S(6);
    }
    P->content_h = y;
    SCROLLINFO si{sizeof(si), SIF_RANGE | SIF_PAGE, 0, P->content_h, static_cast<UINT>(cr.bottom - S(kHeaderH)), 0, 0};
    SetScrollInfo(P->hwnd, SB_VERT, &si, TRUE);
}

int max_scroll() {
    RECT cr{};
    GetClientRect(P->hwnd, &cr);
    return std::max(0, static_cast<int>(P->content_h - (cr.bottom - S(kHeaderH))));
}

void set_scroll(int v) {
    v = std::clamp(v, 0, max_scroll());
    if (v == P->scroll) return;
    P->scroll = v;
    SetScrollPos(P->hwnd, SB_VERT, v, TRUE);
    InvalidateRect(P->hwnd, nullptr, FALSE);
}

int hit_test(int x, int y) {
    if (y < S(kHeaderH)) return -1;
    for (size_t i = 0; i < P->tiles.size(); ++i) {
        RECT r = P->tiles[i].rc;
        OffsetRect(&r, 0, -P->scroll);
        POINT pt{x, y};
        if (PtInRect(&r, pt)) return static_cast<int>(i);
    }
    return -1;
}

/* 后台线程：用 GDI+ 读取每个文件的首帧并缩成缩略图 */
void load_thumbs(std::vector<std::pair<std::string, std::string>> files, HWND hwnd) {
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) return;
    const int tw = 88, th = 72;
    for (const auto& f : files) {
        if (P && P->stop.load()) break;
        HBITMAP hb = nullptr;
        {
            std::wstring path = utf8_to_wide(f.second);
            Gdiplus::Bitmap src(path.c_str());
            if (src.GetLastStatus() == Gdiplus::Ok && src.GetWidth() > 0 && src.GetHeight() > 0) {
                Gdiplus::Bitmap dst(tw, th, PixelFormat32bppARGB);
                Gdiplus::Graphics g(&dst);
                g.Clear(Gdiplus::Color(255, 255, 255, 255));
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                double sc = std::min(static_cast<double>(tw) / src.GetWidth(), static_cast<double>(th) / src.GetHeight());
                int w = static_cast<int>(src.GetWidth() * sc), h = static_cast<int>(src.GetHeight() * sc);
                g.DrawImage(&src, (tw - w) / 2, (th - h) / 2, w, h);
                dst.GetHBITMAP(Gdiplus::Color(255, 255, 255), &hb);
            }
        }
        if (!hb) continue;
        {
            std::lock_guard<std::mutex> lk(P->mtx);
            if (P->stop.load()) { DeleteObject(hb); break; }
            auto it = P->thumbs.find(f.first);
            if (it != P->thumbs.end()) DeleteObject(it->second);
            P->thumbs[f.first] = hb;
        }
        PostMessageW(hwnd, WM_THUMB_READY, 0, 0);
    }
    Gdiplus::GdiplusShutdown(token);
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

    /* 网格区域（裁剪在标题栏之下） */
    int saved = SaveDC(mem);
    IntersectClipRect(mem, 0, S(kHeaderH), cr.right, cr.bottom);
    for (const auto& h : P->headers) {
        int y = h.y - P->scroll;
        if (y + S(30) < S(kHeaderH) || y > cr.bottom) continue;
        SelectObject(mem, P->fonts.bold);
        SetTextColor(mem, t.accent);
        RECT tr{S(kPadX), y, cr.right - S(kPadX), y + S(28)};
        DrawTextW(mem, h.text.c_str(), -1, &tr, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }
    {
        std::lock_guard<std::mutex> lk(P->mtx);
        for (size_t i = 0; i < P->tiles.size(); ++i) {
            const Tile& tl = P->tiles[i];
            RECT r = tl.rc;
            OffsetRect(&r, 0, -P->scroll);
            if (r.bottom < S(kHeaderH) || r.top > cr.bottom) continue;
            bool sel = tl.value == P->current;
            bool hot = static_cast<int>(i) == P->hover;
            HBRUSH fb = CreateSolidBrush(hot ? t.ctrl_line : t.ctrl);
            HPEN pen = CreatePen(PS_SOLID, sel ? S(2) : 1, sel ? t.accent : t.ctrl_line);
            HGDIOBJ ob = SelectObject(mem, fb);
            HGDIOBJ op = SelectObject(mem, pen);
            RoundRect(mem, r.left, r.top, r.right, r.bottom, S(12), S(12));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(fb);
            DeleteObject(pen);

            int tx = r.left + (S(kTileW) - S(kThumbW)) / 2, ty = r.top + S(8);
            auto it = P->thumbs.find(tl.thumb_key);
            if (it != P->thumbs.end()) {
                HDC src = CreateCompatibleDC(mem);
                HGDIOBJ os = SelectObject(src, it->second);
                SetStretchBltMode(mem, HALFTONE);
                StretchBlt(mem, tx, ty, S(kThumbW), S(kThumbH), src, 0, 0, 88, 72, SRCCOPY);
                SelectObject(src, os);
                DeleteDC(src);
            } else {
                RECT ph{tx, ty, tx + S(kThumbW), ty + S(kThumbH)};
                HBRUSH pb = CreateSolidBrush(t.line);
                FillRect(mem, &ph, pb);
                DeleteObject(pb);
            }
            SelectObject(mem, P->fonts.small);
            SetTextColor(mem, tl.group ? t.accent : t.sub);
            RECT lr{r.left, r.top + S(8) + S(kThumbH) + S(4), r.right, r.bottom - S(4)};
            DrawTextW(mem, tl.label.c_str(), -1, &lr, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        }
    }
    RestoreDC(mem, saved);

    /* 固定标题栏 */
    RECT hr{0, 0, cr.right, S(kHeaderH)};
    HBRUSH hb = CreateSolidBrush(t.panel);
    FillRect(mem, &hr, hb);
    DeleteObject(hb);
    SelectObject(mem, P->fonts.title);
    SetTextColor(mem, t.text);
    RECT tt{S(kPadX), S(10), cr.right, S(40)};
    DrawTextW(mem, L"选择动画", -1, &tt, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    SelectObject(mem, P->fonts.small);
    SetTextColor(mem, t.sub);
    RECT st{S(kPadX), S(38), cr.right - S(kPadX), S(60)};
    DrawTextW(mem, L"点击缩略图选用。「整组轮播」会在同类动画之间轮换；Esc 或点击窗口外取消", -1, &st,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    HPEN lp = CreatePen(PS_SOLID, 1, t.line);
    HGDIOBJ op2 = SelectObject(mem, lp);
    MoveToEx(mem, 0, S(kHeaderH) - 1, nullptr);
    LineTo(mem, cr.right, S(kHeaderH) - 1);
    SelectObject(mem, op2);
    DeleteObject(lp);

    BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(P->hwnd, &ps);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (!P) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint();
        return 0;
    case WM_THUMB_READY:
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        int h = hit_test(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        if (!P->tracking) {
            TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&te);
            P->tracking = true;
        }
        if (h != P->hover) {
            P->hover = h;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        P->tracking = false;
        if (P->hover != -1) {
            P->hover = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        int h = hit_test(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
        if (h >= 0) {
            P->result = P->tiles[h].value;
            P->picked = true;
            P->done = true;
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        set_scroll(P->scroll - GET_WHEEL_DELTA_WPARAM(wp) * S(60) / WHEEL_DELTA);
        return 0;
    case WM_VSCROLL: {
        SCROLLINFO si{sizeof(si), SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(hwnd, SB_VERT, &si);
        int v = P->scroll;
        switch (LOWORD(wp)) {
        case SB_LINEUP: v -= S(40); break;
        case SB_LINEDOWN: v += S(40); break;
        case SB_PAGEUP: v -= static_cast<int>(si.nPage); break;
        case SB_PAGEDOWN: v += static_cast<int>(si.nPage); break;
        case SB_THUMBTRACK: v = si.nTrackPos; break;
        default: break;
        }
        set_scroll(v);
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) P->done = true;
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) P->done = true;
        return 0;
    case WM_CLOSE:
        P->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool pick_animation(HWND owner, const std::string& current, std::string& out_value) {
    if (P) return false;
    Picker pk;
    P = &pk;
    pk.current = current;
    if (pk.current.size() > 3 && std::isdigit(static_cast<unsigned char>(pk.current[0])) &&
        std::isdigit(static_cast<unsigned char>(pk.current[1])) && pk.current[2] == '_') {
        pk.current.erase(0, 3);
    }

    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hinst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"AIBOXAnimPicker";
        RegisterClassW(&wc);
        registered = true;
    }

    pk.dpi = dpi_of(owner);
    make_fonts(pk.fonts, pk.dpi);
    scan_files();
    build_tiles();

    RECT orc{};
    GetWindowRect(owner, &orc);
    int w = S(kW), h = S(kH);
    int x = orc.left + ((orc.right - orc.left) - w) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - h) / 2;
    pk.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"AIBOXAnimPicker", L"选择动画",
                              WS_POPUP | WS_BORDER | WS_VSCROLL | WS_CLIPCHILDREN, x, y, w, h, owner, nullptr, g_hinst, nullptr);
    if (!pk.hwnd) {
        free_fonts(pk.fonts);
        P = nullptr;
        return false;
    }
    layout();
    /* 把当前选中的磁贴滚动到可见区域 */
    for (const auto& t : pk.tiles) {
        if (t.value == pk.current) {
            set_scroll(t.rc.top - S(kHeaderH) - S(30));
            break;
        }
    }
    pk.loader = std::thread(load_thumbs, pk.files, pk.hwnd);

    EnableWindow(owner, FALSE);
    ShowWindow(pk.hwnd, SW_SHOW);
    SetForegroundWindow(pk.hwnd);
    SetFocus(pk.hwnd);

    MSG m{};
    bool quit = false;
    while (!pk.done) {
        BOOL r = GetMessageW(&m, nullptr, 0, 0);
        if (r <= 0) { quit = (r == 0); break; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    EnableWindow(owner, TRUE);
    pk.stop.store(true);
    if (pk.loader.joinable()) pk.loader.join();
    DestroyWindow(pk.hwnd);
    SetForegroundWindow(owner);
    for (auto& kv : pk.thumbs) DeleteObject(kv.second);
    free_fonts(pk.fonts);
    bool picked = pk.picked;
    if (picked) out_value = pk.result;
    P = nullptr;
    if (quit) PostQuitMessage(static_cast<int>(m.wParam));
    return picked;
}

} // namespace ui
