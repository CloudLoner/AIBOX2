#include <algorithm>
#include <cctype>
#include <cstdio>
#include <unordered_set>

#include "app_state.h"
#include <commdlg.h>
#include <shellapi.h>
#include "ui_api.h"
#include "ui_common.h"

namespace ui {

namespace {

/* ---------------- 控件 ID ---------------- */
enum Ctl : int {
    ID_NAV = 3000, /* + page */

    ID_OV_STATUS = 3100, ID_OV_LIVE, ID_OV_PAUSE, ID_OV_SYNC, ID_OV_RELOAD,

    ID_W_MIN = 3200, ID_W_STYLE, ID_W_ANIM, ID_W_DUR, ID_W_TEST,
    ID_S_MIN, ID_S_STYLE, ID_S_ANIM, ID_S_DUR, ID_S_TEST,
    ID_OFF_WARN, ID_OFF_TIME, ID_W_STICKY, ID_S_STICKY,

    ID_M_ENABLE = 3300, ID_MI_STYLE, ID_MI_ANIM, ID_MI_DUR, ID_MI_STICKY,
    ID_MS_STYLE, ID_MS_ANIM, ID_MS_DUR, ID_M_TEST, ID_M_TEST_START,
    ID_CAL_ENABLE, ID_CAL_URL, ID_CAL_LEAD, ID_CAL_STATUS, ID_CAL_SYNC,

    ID_B_ENABLE = 3400, ID_B_KPS, ID_B_WIN, ID_B_CPU, ID_B_MIN, ID_B_EXIT, ID_B_ANIM, ID_B_TEST, ID_B_LIVE,

    ID_C_ENABLE = 3500, ID_C_SEC, ID_C_PAGE, /* ID_C_PAGE + 0..6 */

    ID_P_PACK = 3600, ID_P_SYNC, ID_P_DIR, ID_P_RESET,

    ID_V_ENABLE = 3650, ID_V_CSV, ID_V_BROWSE, ID_V_GROUP, ID_V_GPREV, ID_V_GNEXT,
    ID_V_GSIZE, ID_V_SHUFFLE, ID_V_ACCENT, ID_V_WSEC, ID_V_ESEC,
    ID_V_PREV, ID_V_PAUSE, ID_V_NEXT, ID_V_OPEN, ID_V_CLOSE, ID_V_LIVE1, ID_V_LIVE2,

    ID_T_STYLE = 3700, ID_T_COLOR, ID_T_ANIM, ID_T_TITLE, ID_T_SUB, ID_T_DUR, ID_T_STICKY, ID_T_SEND, ID_T_CLEAR,

    ID_SYS_AUTOSTART = 3800, ID_SYS_OFFLINE, ID_SYS_CITY, ID_SYS_PORT,
};

constexpr UINT_PTR IDT_APPLY = 1;
constexpr UINT_PTR IDT_LIVE = 2;

constexpr int kSide = 200;
constexpr int kPad = 32;
constexpr int kRowH = 44;
constexpr int kLabelW = 150;
constexpr int kWinW = 940;
constexpr int kWinH = 640;

const wchar_t* kPageNames[PAGE_COUNT] = {L"概览", L"提醒", L"会议", L"工作状态", L"页面轮播", L"宠物", L"英语学习", L"通知测试", L"系统"};
const wchar_t* kPageTitles[PAGE_COUNT] = {L"概览", L"提醒", L"会议联动", L"工作状态", L"页面轮播", L"宠物", L"英语学习", L"通知测试", L"系统"};

const char* kCarouselIds[7] = {"overview", "clock", "weather", "monitor", "timer", "pet", "vocab"};
const wchar_t* kCarouselLabels[7] = {L"综合", L"时钟", L"天气", L"监控", L"计时", L"宠物", L"单词"};

struct State {
    HWND hwnd = nullptr;
    Fonts fonts;
    UINT dpi = 96;
    int page = -1;
    bool built[PAGE_COUNT] = {};
    std::vector<HWND> ctrls[PAGE_COUNT];
    HWND nav[PAGE_COUNT] = {};
    HWND title = nullptr;
    bool loading = false;
    bool apply_pending = false;
    std::wstring last_status, last_live, last_busy_live, last_cal, last_v1, last_v2;
};
State g;
std::unordered_set<HWND> g_sub_labels;
std::unordered_set<HWND> g_accent_labels;

int S(int v) { return px(v, g.dpi); }
HWND C(int id) { return g.hwnd ? GetDlgItem(g.hwnd, id) : nullptr; }

/* ---------------- 取值/赋值辅助 ---------------- */
int geti(int id, int fallback, int lo, int hi) {
    HWND c = C(id);
    if (!c) return fallback;
    BOOL ok = FALSE;
    UINT v = GetDlgItemInt(g.hwnd, id, &ok, FALSE);
    if (!ok) return fallback;
    return std::clamp(static_cast<int>(v), lo, hi);
}

std::string gets(int id, const std::string& fallback) {
    HWND c = C(id);
    if (!c) return fallback;
    wchar_t buf[160] = {0};
    GetWindowTextW(c, buf, 160);
    return wide_to_utf8(buf);
}

std::string gets_long(int id, const std::string& fallback) {
    HWND c = C(id);
    if (!c) return fallback;
    std::wstring buf(2048, L'\0');
    int n = GetWindowTextW(c, buf.data(), 2048);
    buf.resize(n > 0 ? n : 0);
    return wide_to_utf8(buf);
}

void seti(int id, int v) {
    HWND c = C(id);
    if (c) SetWindowTextW(c, std::to_wstring(v).c_str());
}

void sets(int id, const std::string& v) {
    HWND c = C(id);
    if (c) SetWindowTextW(c, utf8_to_wide(v).c_str());
}

std::string sanitize(const std::string& in) {
    std::string out;
    for (unsigned char ch : in) out.push_back((ch == '"' || ch == '\\' || ch < 0x20) ? ' ' : static_cast<char>(ch));
    return out;
}

std::vector<DropItem> style_items() {
    return {{"card", L"文字弹窗"}, {"flash", L"闪烁通知"}, {"anim", L"动画通知"}};
}

/* ---------------- 配置 <-> 控件 ---------------- */
void refresh_values(const AgentConfig& c) {
    if (!g.hwnd) return;
    g.loading = true;
    auto drop = [&](int id, const std::string& v) { if (HWND h = C(id)) drop_select(h, v); };
    auto anim = [&](int id, const std::string& v) { if (HWND h = C(id)) anim_set(h, v); };
    auto tog = [&](int id, bool on) { if (HWND h = C(id)) toggle_set(h, on); };

    seti(ID_W_MIN, c.water_remind_min); drop(ID_W_STYLE, c.water_style); anim(ID_W_ANIM, c.water_anim); seti(ID_W_DUR, c.water_dur_sec); tog(ID_W_STICKY, c.water_sticky);
    seti(ID_S_MIN, c.sit_remind_min);   drop(ID_S_STYLE, c.sit_style);   anim(ID_S_ANIM, c.sit_anim);   seti(ID_S_DUR, c.sit_dur_sec); tog(ID_S_STICKY, c.sit_sticky);
    seti(ID_OFF_WARN, c.off_work_warn_min); sets(ID_OFF_TIME, c.off_work);

    tog(ID_M_ENABLE, c.meeting_enable);
    drop(ID_MI_STYLE, c.meeting_invite_style); anim(ID_MI_ANIM, c.meeting_invite_anim); seti(ID_MI_DUR, c.meeting_invite_dur);
    tog(ID_MI_STICKY, c.meeting_invite_sticky);
    drop(ID_MS_STYLE, c.meeting_start_style); anim(ID_MS_ANIM, c.meeting_start_anim); seti(ID_MS_DUR, c.meeting_start_dur);
    tog(ID_CAL_ENABLE, c.cal_enable); sets(ID_CAL_URL, c.cal_url); seti(ID_CAL_LEAD, c.cal_lead_min);

    tog(ID_B_ENABLE, c.busy_enable);
    seti(ID_B_KPS, c.busy_kps); seti(ID_B_WIN, c.busy_window_sec); seti(ID_B_CPU, c.busy_cpu);
    seti(ID_B_MIN, c.busy_min_show_sec); seti(ID_B_EXIT, c.busy_exit_sec); anim(ID_B_ANIM, c.busy_anim);

    tog(ID_C_ENABLE, c.carousel_enable);
    seti(ID_C_SEC, c.carousel_sec);
    std::string pages = "," + c.carousel_pages + ",";
    for (int i = 0; i < 7; ++i) tog(ID_C_PAGE + i, pages.find(std::string(",") + kCarouselIds[i] + ",") != std::string::npos);

    drop(ID_P_PACK, c.pet_pack);

    tog(ID_V_ENABLE, c.vocab_enable);
    sets(ID_V_CSV, c.vocab_csv.empty() ? g_vocab.loaded_path() : c.vocab_csv);
    seti(ID_V_GSIZE, c.vocab_group_size);
    tog(ID_V_SHUFFLE, c.vocab_shuffle);
    drop(ID_V_ACCENT, c.vocab_accent);
    seti(ID_V_WSEC, c.vocab_word_sec);
    seti(ID_V_ESEC, c.vocab_example_sec);
    if (HWND h = C(ID_V_GROUP)) {
        std::vector<DropItem> items;
        auto labels = g_vocab.group_labels();
        for (size_t i = 0; i < labels.size(); ++i) {
            items.push_back({std::to_string(i + 1), utf8_to_wide(labels[i])});
        }
        if (items.empty()) items.push_back({"1", L"未加载词表"});
        drop_set_items(h, std::move(items));
        drop_select(h, std::to_string(c.vocab_group));
    }

    tog(ID_SYS_OFFLINE, c.offline_mode);
    sets(ID_SYS_CITY, c.city);
    sets(ID_SYS_PORT, c.port);
    if (HWND h = C(ID_SYS_AUTOSTART)) toggle_set(h, is_autostart_enabled());
    if (HWND h = C(ID_OV_PAUSE)) toggle_set(h, g_paused.load());
    g.loading = false;
}

void apply_controls(AgentConfig& c) {
    auto drop = [&](int id, std::string& dst) { if (HWND h = C(id)) dst = drop_value(h); };
    auto anim = [&](int id, std::string& dst) { if (HWND h = C(id)) { std::string v = anim_value(h); if (!v.empty()) dst = v; } };
    auto tog = [&](int id, bool& dst) { if (HWND h = C(id)) dst = toggle_get(h); };

    c.water_remind_min = geti(ID_W_MIN, c.water_remind_min, 0, 600);
    drop(ID_W_STYLE, c.water_style); anim(ID_W_ANIM, c.water_anim);
    c.water_dur_sec = geti(ID_W_DUR, c.water_dur_sec, 1, 600);
    tog(ID_W_STICKY, c.water_sticky);
    c.sit_remind_min = geti(ID_S_MIN, c.sit_remind_min, 0, 600);
    drop(ID_S_STYLE, c.sit_style); anim(ID_S_ANIM, c.sit_anim);
    c.sit_dur_sec = geti(ID_S_DUR, c.sit_dur_sec, 1, 600);
    tog(ID_S_STICKY, c.sit_sticky);
    c.off_work_warn_min = geti(ID_OFF_WARN, c.off_work_warn_min, 0, 600);
    std::string ow = gets(ID_OFF_TIME, c.off_work);
    if (ow.size() == 5 && ow[2] == ':' && std::isdigit(static_cast<unsigned char>(ow[0])) && std::isdigit(static_cast<unsigned char>(ow[1])) &&
        std::isdigit(static_cast<unsigned char>(ow[3])) && std::isdigit(static_cast<unsigned char>(ow[4]))) {
        c.off_work = ow;
    }

    tog(ID_M_ENABLE, c.meeting_enable);
    drop(ID_MI_STYLE, c.meeting_invite_style); anim(ID_MI_ANIM, c.meeting_invite_anim);
    c.meeting_invite_dur = geti(ID_MI_DUR, c.meeting_invite_dur, 1, 600);
    tog(ID_MI_STICKY, c.meeting_invite_sticky);
    drop(ID_MS_STYLE, c.meeting_start_style); anim(ID_MS_ANIM, c.meeting_start_anim);
    c.meeting_start_dur = geti(ID_MS_DUR, c.meeting_start_dur, 1, 600);
    tog(ID_CAL_ENABLE, c.cal_enable);
    if (C(ID_CAL_URL)) {
        std::string u = gets_long(ID_CAL_URL, c.cal_url);
        size_t a = u.find_first_not_of(" \t\r\n"), z = u.find_last_not_of(" \t\r\n");
        c.cal_url = (a == std::string::npos) ? "" : u.substr(a, z - a + 1);
    }
    c.cal_lead_min = geti(ID_CAL_LEAD, c.cal_lead_min, 0, 120);

    tog(ID_B_ENABLE, c.busy_enable);
    c.busy_kps = geti(ID_B_KPS, c.busy_kps, 1, 50);
    c.busy_window_sec = geti(ID_B_WIN, c.busy_window_sec, 2, 30);
    c.busy_cpu = geti(ID_B_CPU, c.busy_cpu, 0, 100);
    c.busy_min_show_sec = geti(ID_B_MIN, c.busy_min_show_sec, 1, 600);
    c.busy_exit_sec = geti(ID_B_EXIT, c.busy_exit_sec, 1, 600);
    anim(ID_B_ANIM, c.busy_anim);

    tog(ID_C_ENABLE, c.carousel_enable);
    c.carousel_sec = geti(ID_C_SEC, c.carousel_sec, 3, 3600);
    if (C(ID_C_PAGE)) {
        std::string pages;
        for (int i = 0; i < 7; ++i) {
            if (toggle_get(C(ID_C_PAGE + i))) {
                if (!pages.empty()) pages += ",";
                pages += kCarouselIds[i];
            }
        }
        c.carousel_pages = pages;
    }

    tog(ID_V_ENABLE, c.vocab_enable);
    if (C(ID_V_CSV)) {
        std::string p = gets_long(ID_V_CSV, c.vocab_csv);
        size_t a = p.find_first_not_of(" \t\r\n"), z = p.find_last_not_of(" \t\r\n");
        c.vocab_csv = (a == std::string::npos) ? "" : p.substr(a, z - a + 1);
    }
    c.vocab_group_size = geti(ID_V_GSIZE, c.vocab_group_size, 5, 200);
    if (HWND h = C(ID_V_GROUP)) {
        std::string gv = drop_value(h);
        int gnum = atoi(gv.c_str());
        if (gnum >= 1) c.vocab_group = gnum;
    }
    tog(ID_V_SHUFFLE, c.vocab_shuffle);
    drop(ID_V_ACCENT, c.vocab_accent);
    c.vocab_word_sec = geti(ID_V_WSEC, c.vocab_word_sec, 2, 120);
    c.vocab_example_sec = geti(ID_V_ESEC, c.vocab_example_sec, 0, 120);

    tog(ID_SYS_OFFLINE, c.offline_mode);
    if (C(ID_SYS_CITY)) {
        std::string city = gets(ID_SYS_CITY, c.city);
        if (!city.empty()) c.city = city;
    }
    if (C(ID_SYS_PORT)) {
        std::string port = gets(ID_SYS_PORT, c.port);
        c.port = port.empty() ? "auto" : port;
    }
}

void apply_now() {
    if (!g.hwnd) return;
    KillTimer(g.hwnd, IDT_APPLY);
    g.apply_pending = false;
    AgentConfig c;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        c = g_cfg;
    }
    apply_controls(c);
    push_cfg(c);
}

void schedule_apply() {
    if (!g.hwnd) return;
    g.apply_pending = true;
    SetTimer(g.hwnd, IDT_APPLY, 350, nullptr);
}

/* ---------------- 页面构建 ---------------- */
class Builder {
public:
    explicit Builder(int page) : page_(page), y_(S(88)) {}

    void section(const wchar_t* text) {
        if (y_ > S(88)) y_ += S(8);
        HWND h = label(text, S(kSide + kPad), y_, S(500), S(24), g.fonts.bold);
        g_accent_labels.insert(h);
        y_ += S(30);
    }
    void begin_row(const wchar_t* text = L"") {
        x_ = S(kSide + kPad);
        if (text && text[0]) label(text, x_, y_ + S(11), S(kLabelW), S(22), g.fonts.body);
        x_ += S(kLabelW);
    }
    void begin_full_row() { x_ = S(kSide + kPad); }
    void end_row() { y_ += S(kRowH); }
    void skip(int dx) { x_ += S(dx); }

    /* 在当前位置放一行会被定时刷新的文字（通过控件 ID 查找） */
    HWND live_line(int id, HFONT f, int w, bool sub) {
        HWND c = label(L"", x_, y_ + S(8), S(w), S(28), f);
        SetWindowLongPtrW(c, GWLP_ID, id);
        if (sub) g_sub_labels.insert(c);
        return c;
    }

    HWND label(const std::wstring& t, int x, int y, int w, int h, HFONT f) {
        HWND c = CreateWindowW(L"STATIC", t.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, x, y, w, h, g.hwnd,
                               nullptr, g_hinst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(f), FALSE);
        g.ctrls[page_].push_back(c);
        return c;
    }
    void suffix(const wchar_t* t, int w = 80) {
        HWND c = label(t, x_, y_ + S(11), S(w), S(22), g.fonts.small);
        g_sub_labels.insert(c);
        x_ += S(w) + S(6);
    }
    void hint(const wchar_t* t, int w = 440) {
        HWND c = label(t, x_, y_ + S(11), S(w), S(22), g.fonts.small);
        g_sub_labels.insert(c);
        x_ += S(w);
    }
    HWND toggle(int id) {
        HWND c = make_owner_ctrl(g.hwnd, Kind::Toggle, id, L"", x_, y_ + S((kRowH - 24) / 2), S(44), S(24), g.fonts.body);
        g.ctrls[page_].push_back(c);
        x_ += S(44) + S(12);
        return c;
    }
    HWND number(int id, int w = 64) {
        HWND c = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL,
                               x_, y_ + S((kRowH - 28) / 2), S(w), S(28), g.hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), g_hinst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g.fonts.body), FALSE);
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(8);
        return c;
    }
    HWND text(int id, int w) {
        HWND c = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                               x_, y_ + S((kRowH - 28) / 2), S(w), S(28), g.hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), g_hinst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g.fonts.body), FALSE);
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(8);
        return c;
    }
    HWND drop(int id, std::vector<DropItem> items, int w = 140) {
        HWND c = make_owner_ctrl(g.hwnd, Kind::Dropdown, id, L"", x_, y_ + S((kRowH - 30) / 2), S(w), S(30), g.fonts.body);
        drop_set_items(c, std::move(items));
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(8);
        return c;
    }
    HWND anim(int id, int w = 200) {
        HWND c = make_owner_ctrl(g.hwnd, Kind::AnimPick, id, L"", x_, y_ + S((kRowH - 30) / 2), S(w), S(30), g.fonts.body);
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(8);
        return c;
    }
    HWND button(int id, const wchar_t* t, bool primary = false, int w = 120) {
        HWND c = make_owner_ctrl(g.hwnd, primary ? Kind::ButtonPrimary : Kind::Button, id, t, x_, y_ + S((kRowH - 32) / 2), S(w), S(32), g.fonts.body);
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(10);
        return c;
    }
    HWND chip(int id, const wchar_t* t, int w = 84) {
        HWND c = make_owner_ctrl(g.hwnd, Kind::Chip, id, t, x_, y_ + S((kRowH - 30) / 2), S(w), S(30), g.fonts.body);
        g.ctrls[page_].push_back(c);
        x_ += S(w) + S(8);
        return c;
    }

private:
    int page_;
    int y_;
    int x_ = 0;
};

std::vector<DropItem> pack_items() {
    std::vector<DropItem> items;
    for (const auto& p : scan_pet_packs()) items.push_back({p.name, utf8_to_wide(p.name + "  (" + std::to_string(p.file_count) + ")")});
    if (items.empty()) items.push_back({"", L"（pet-packs 目录下没有宠物包）"});
    return items;
}

void build_overview() {
    Builder b(PAGE_OVERVIEW);
    b.section(L"连接");
    b.begin_full_row();
    b.live_line(ID_OV_STATUS, g.fonts.bold, 660, false);
    b.end_row();
    b.begin_full_row();
    b.live_line(ID_OV_LIVE, g.fonts.body, 680, true);
    b.end_row();
    b.section(L"操作");
    b.begin_row(L"暂停串口");
    b.toggle(ID_OV_PAUSE);
    b.hint(L"刷写固件前打开，会释放 COM 口");
    b.end_row();
    b.begin_row();
    b.button(ID_OV_SYNC, L"立即同步时间");
    b.button(ID_OV_RELOAD, L"重新载入 config.ini", false, 170);
    b.end_row();
}

void build_remind() {
    Builder b(PAGE_REMIND);
    b.section(L"喝水提醒");
    b.begin_row(L"提醒间隔");
    b.number(ID_W_MIN); b.suffix(L"分钟（0 = 关闭）", 130);
    b.button(ID_W_TEST, L"测试", false, 70);
    b.end_row();
    b.begin_row(L"弹出方式");
    b.drop(ID_W_STYLE, style_items(), 120); b.anim(ID_W_ANIM, 190);
    b.number(ID_W_DUR, 56); b.suffix(L"秒", 24);
    b.skip(14); b.toggle(ID_W_STICKY); b.hint(L"不自动消失，按设备任意键确认", 220);
    b.end_row();
    b.section(L"久坐提醒");
    b.begin_row(L"提醒间隔");
    b.number(ID_S_MIN); b.suffix(L"分钟（0 = 关闭）", 130);
    b.button(ID_S_TEST, L"测试", false, 70);
    b.end_row();
    b.begin_row(L"弹出方式");
    b.drop(ID_S_STYLE, style_items(), 120); b.anim(ID_S_ANIM, 190);
    b.number(ID_S_DUR, 56); b.suffix(L"秒", 24);
    b.skip(14); b.toggle(ID_S_STICKY); b.hint(L"不自动消失，按设备任意键确认", 220);
    b.end_row();
    b.section(L"下班");
    b.begin_row(L"下班时间");
    b.text(ID_OFF_TIME, 90); b.hint(L"24 小时制，如 18:30", 200);
    b.end_row();
    b.begin_row(L"提前提醒");
    b.number(ID_OFF_WARN); b.suffix(L"分钟（0 = 关闭）", 130);
    b.end_row();
}

void build_meeting() {
    Builder b(PAGE_MEETING);
    b.section(L"Teams / 飞书");
    b.begin_row(L"会议联动");
    b.toggle(ID_M_ENABLE); b.hint(L"来电、会议邀请与开始时通知（原生监听，不轮询）", 400);
    b.end_row();
    b.section(L"来电 / 邀请");
    b.begin_row(L"弹出方式");
    b.drop(ID_MI_STYLE, style_items(), 120); b.anim(ID_MI_ANIM, 190);
    b.end_row();
    b.begin_row(L"显示时长");
    b.number(ID_MI_DUR, 56); b.suffix(L"秒", 24);
    b.skip(14); b.toggle(ID_MI_STICKY); b.hint(L"需要在设备上手动取消", 200);
    b.end_row();
    b.section(L"会议开始");
    b.begin_row(L"弹出方式");
    b.drop(ID_MS_STYLE, style_items(), 120); b.anim(ID_MS_ANIM, 190);
    b.end_row();
    b.begin_row(L"显示时长");
    b.number(ID_MS_DUR, 56); b.suffix(L"秒", 24);
    b.button(ID_M_TEST_START, L"测试会议开始", false, 130);
    b.end_row();
    b.begin_row();
    b.button(ID_M_TEST, L"测试来电");
    b.end_row();
    b.section(L"日历订阅（到点提醒）");
    b.begin_row(L"启用");
    b.toggle(ID_CAL_ENABLE); b.hint(L"每 15 分钟同步一次，只读；到会议开始时间弹出", 400);
    b.end_row();
    b.begin_row(L"ICS 链接");
    b.text(ID_CAL_URL, 420);
    b.end_row();
    b.begin_row(L"提前提醒");
    b.number(ID_CAL_LEAD, 56); b.suffix(L"分钟（0 = 仅到点）", 140);
    b.end_row();
    b.begin_row(L"同步状态");
    b.live_line(ID_CAL_STATUS, g.fonts.body, 300, true);
    b.skip(310); b.button(ID_CAL_SYNC, L"立即同步", false, 90);
    b.end_row();
    b.begin_row();
    b.hint(L"Outlook 网页版：设置 → 日历 → 共享日历 → 发布日历 → 复制 ICS 链接", 560);
    b.end_row();
}

void build_busy() {
    Builder b(PAGE_BUSY);
    b.section(L"疯狂工作时宠物自动弹出");
    b.begin_row(L"启用");
    b.toggle(ID_B_ENABLE); b.hint(L"只统计键盘与鼠标的次数，不记录按了什么键", 400);
    b.end_row();
    b.begin_row(L"键速阈值");
    b.number(ID_B_KPS); b.suffix(L"次/秒（键盘按键 + 鼠标点击/滚轮）", 300);
    b.end_row();
    b.begin_row(L"统计窗口");
    b.number(ID_B_WIN); b.suffix(L"秒（取平均）", 120);
    b.end_row();
    b.begin_row(L"CPU 阈值");
    b.number(ID_B_CPU); b.suffix(L"%（0 = 不使用，键速或 CPU 任一超标即触发）", 340);
    b.end_row();
    b.begin_row(L"最短显示");
    b.number(ID_B_MIN); b.suffix(L"秒", 24);
    b.end_row();
    b.begin_row(L"收起延迟");
    b.number(ID_B_EXIT); b.suffix(L"秒（回落到阈值一半以下后）", 220);
    b.end_row();
    b.begin_row(L"弹出动画");
    b.anim(ID_B_ANIM, 220); b.button(ID_B_TEST, L"测试弹出", false, 100);
    b.end_row();
    b.begin_row(L"实时");
    b.live_line(ID_B_LIVE, g.fonts.body, 460, true);
    b.end_row();
}

void build_carousel() {
    Builder b(PAGE_CAROUSEL);
    b.section(L"box 页面轮播");
    b.begin_row(L"启用");
    b.toggle(ID_C_ENABLE); b.hint(L"按间隔依次切换 box 上的页面", 300);
    b.end_row();
    b.begin_row(L"切换间隔");
    b.number(ID_C_SEC); b.suffix(L"秒（最小 3）", 120);
    b.end_row();
    b.begin_row(L"轮播页面");
    for (int i = 0; i < 7; ++i) b.chip(ID_C_PAGE + i, kCarouselLabels[i], 68);
    b.end_row();
    b.begin_row();
    b.hint(L"至少选择 2 个页面才会轮播；PC 锁屏时不切页", 420);
    b.end_row();
}

void build_pet() {
    Builder b(PAGE_PET);
    b.section(L"宠物包");
    b.begin_row(L"当前宠物包");
    b.drop(ID_P_PACK, pack_items(), 300);
    b.end_row();
    b.begin_row();
    b.button(ID_P_SYNC, L"追加 / 同步当前包", true, 170);
    b.button(ID_P_DIR, L"打开宠物包目录", false, 140);
    b.button(ID_P_RESET, L"还原内置猫", false, 120);
    b.end_row();
    b.begin_row();
    b.hint(L"切换宠物包会清空设备上的旧动图并重新导入，需要等待片刻", 520);
    b.end_row();
}

void build_vocab() {
    Builder b(PAGE_VOCAB);
    b.section(L"生词本分组轮询");
    b.begin_row(L"自动轮询");
    b.toggle(ID_V_ENABLE); b.hint(L"在盒子「单词」页按「单词 → 简单例句」自动循环播放", 400);
    b.end_row();
    b.begin_row(L"词表文件");
    b.text(ID_V_CSV, 360); b.button(ID_V_BROWSE, L"浏览...", false, 80);
    b.end_row();
    b.begin_row(L"当前分组");
    b.drop(ID_V_GROUP, {{"1", L"第 1 组"}}, 290);
    b.button(ID_V_GPREV, L"上一组", false, 76);
    b.button(ID_V_GNEXT, L"下一组", false, 76);
    b.end_row();
    b.begin_row(L"每组词数");
    b.number(ID_V_GSIZE, 56); b.suffix(L"词/组", 50);
    b.skip(10); b.toggle(ID_V_SHUFFLE); b.hint(L"随机顺序", 72);
    b.skip(10); b.suffix(L"音标", 38);
    b.drop(ID_V_ACCENT, {{"us", L"美式音标"}, {"uk", L"英式音标"}, {"both", L"英美双显"}}, 118);
    b.end_row();
    b.section(L"显示时长与单独开关");
    b.begin_row(L"单词时长");
    b.number(ID_V_WSEC, 56); b.suffix(L"秒", 28);
    b.skip(18); b.suffix(L"例句时长", 68);
    b.number(ID_V_ESEC, 56); b.suffix(L"秒（0 = 不显例句）", 150);
    b.end_row();
    b.begin_row();
    b.button(ID_V_OPEN, L"打开单词页", true, 114);
    b.button(ID_V_CLOSE, L"关闭单词页", false, 114);
    b.button(ID_V_PREV, L"上一词", false, 78);
    b.button(ID_V_PAUSE, L"暂停/继续", false, 96);
    b.button(ID_V_NEXT, L"下一词", false, 78);
    b.end_row();
    b.section(L"当前播放预览");
    b.begin_row(L"单词");
    b.live_line(ID_V_LIVE1, g.fonts.body, 480, true);
    b.end_row();
    b.begin_row(L"例句");
    b.live_line(ID_V_LIVE2, g.fonts.body, 480, false);
    b.end_row();
}

void build_test() {
    Builder b(PAGE_TEST);
    b.section(L"发送一条通知到 box");
    b.begin_row(L"通知类型");
    b.drop(ID_T_STYLE, {{"card", L"文字弹窗"}, {"flash", L"闪烁通知"}, {"anim", L"动画通知"}, {"working", L"顶部胶囊（工作中）"}}, 170);
    b.drop(ID_T_COLOR, {{"blue", L"蓝色"}, {"green", L"绿色"}, {"orange", L"橙色"}, {"red", L"红色"}, {"purple", L"紫色"}, {"pink", L"粉色"}}, 120);
    b.end_row();
    b.begin_row(L"动画");
    b.anim(ID_T_ANIM, 260);
    b.end_row();
    b.begin_row(L"标题");
    b.text(ID_T_TITLE, 420);
    b.end_row();
    b.begin_row(L"副标题");
    b.text(ID_T_SUB, 420);
    b.end_row();
    b.begin_row(L"持续");
    b.number(ID_T_DUR, 56); b.suffix(L"秒", 24);
    b.skip(14); b.toggle(ID_T_STICKY); b.hint(L"需要在设备上手动取消（不会超时）", 260);
    b.end_row();
    b.begin_row();
    b.button(ID_T_SEND, L"发送到 AIBOX", true, 150);
    b.button(ID_T_CLEAR, L"关闭当前通知", false, 140);
    b.end_row();
}

void build_system() {
    Builder b(PAGE_SYSTEM);
    b.section(L"启动与网络");
    b.begin_row(L"开机自启");
    b.toggle(ID_SYS_AUTOSTART); b.hint(L"写入当前用户启动项，不需要管理员权限", 360);
    b.end_row();
    b.begin_row(L"纯离线模式");
    b.toggle(ID_SYS_OFFLINE); b.hint(L"不请求外网天气", 200);
    b.end_row();
    b.begin_row(L"天气城市");
    b.text(ID_SYS_CITY, 100); b.hint(L"城市代码，如 SH", 200);
    b.end_row();
    b.section(L"串口");
    b.begin_row(L"串口");
    b.text(ID_SYS_PORT, 100); b.hint(L"auto = 自动探测 AIBOX，也可填 COM7", 320);
    b.end_row();
}

void init_values_for_page(int page) {
    AgentConfig c;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        c = g_cfg;
    }
    if (page == PAGE_TEST) {
        g.loading = true;
        if (HWND h = C(ID_T_STYLE)) drop_select(h, "anim");
        if (HWND h = C(ID_T_COLOR)) drop_select(h, "pink");
        if (HWND h = C(ID_T_ANIM)) anim_set(h, "success");
        sets(ID_T_TITLE, "自定义通知测试");
        sets(ID_T_SUB, "支持中文、闪烁与动图提醒");
        seti(ID_T_DUR, 8);
        g.loading = false;
    }
    refresh_values(c);
}

void build_page(int page) {
    g.last_status.clear();
    g.last_live.clear();
    g.last_busy_live.clear();
    g.last_cal.clear();
    g.last_v1.clear();
    g.last_v2.clear();
    switch (page) {
    case PAGE_OVERVIEW: build_overview(); break;
    case PAGE_REMIND: build_remind(); break;
    case PAGE_MEETING: build_meeting(); break;
    case PAGE_BUSY: build_busy(); break;
    case PAGE_CAROUSEL: build_carousel(); break;
    case PAGE_PET: build_pet(); break;
    case PAGE_VOCAB: build_vocab(); break;
    case PAGE_TEST: build_test(); break;
    case PAGE_SYSTEM: build_system(); break;
    }
    g.built[page] = true;
    init_values_for_page(page);
}

void layout_nav() {
    int y = S(84);
    for (int i = 0; i < PAGE_COUNT; ++i) {
        if (g.nav[i]) MoveWindow(g.nav[i], S(0), y, S(kSide), S(40), TRUE);
        y += S(42);
    }
}

void destroy_page_controls() {
    for (int p = 0; p < PAGE_COUNT; ++p) {
        for (HWND h : g.ctrls[p]) {
            g_sub_labels.erase(h);
            g_accent_labels.erase(h);
            DestroyWindow(h);
        }
        g.ctrls[p].clear();
        g.built[p] = false;
    }
}

void update_live_texts();

void switch_page(int page) {
    if (page < 0 || page >= PAGE_COUNT || !g.hwnd) return;
    if (g.page >= 0) for (HWND h : g.ctrls[g.page]) ShowWindow(h, SW_HIDE);
    g.page = page;
    if (!g.built[page]) build_page(page);
    for (HWND h : g.ctrls[page]) ShowWindow(h, SW_SHOW);
    for (int i = 0; i < PAGE_COUNT; ++i) if (g.nav[i]) nav_set_selected(g.nav[i], i == page);
    SetWindowTextW(g.title, kPageTitles[page]);
    update_live_texts();
    InvalidateRect(g.hwnd, nullptr, TRUE);
}

void build_chrome() {
    g.title = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, S(kSide + kPad), S(26), S(600), S(40), g.hwnd, nullptr, g_hinst, nullptr);
    SendMessageW(g.title, WM_SETFONT, reinterpret_cast<WPARAM>(g.fonts.title), FALSE);
    for (int i = 0; i < PAGE_COUNT; ++i) {
        g.nav[i] = make_owner_ctrl(g.hwnd, Kind::Nav, ID_NAV + i, kPageNames[i], 0, 0, S(kSide), S(40), g.fonts.body);
    }
    layout_nav();
}

/* ---------------- 实时文字 ---------------- */
void set_text_if_changed(int id, std::wstring& cache, const std::wstring& t) {
    if (cache == t) return;
    cache = t;
    if (HWND h = C(id)) SetWindowTextW(h, t.c_str());
}

void update_live_texts() {
    if (!g.hwnd) return;
    std::string status, view;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        status = g_status_text;
        view = g_current_view;
    }
    int kps10 = g_live_kps10.load();
    wchar_t buf[200];
    swprintf(buf, 200, L"键鼠 %d.%d 次/秒  ·  CPU %d%%  ·  box 页面 %ls  ·  %ls", kps10 / 10, kps10 % 10, g_live_cpu.load(),
             utf8_to_wide(view).c_str(), g_live_busy_shown.load() ? L"疯狂工作宠物显示中" : L"疯狂工作未触发");
    set_text_if_changed(ID_OV_STATUS, g.last_status, status_zh(status));
    set_text_if_changed(ID_OV_LIVE, g.last_live, buf);
    swprintf(buf, 200, L"键鼠 %d.%d 次/秒  ·  CPU %d%%  ·  %ls", kps10 / 10, kps10 % 10, g_live_cpu.load(),
             g_live_busy_shown.load() ? L"显示中" : L"未触发");
    set_text_if_changed(ID_B_LIVE, g.last_busy_live, buf);
    set_text_if_changed(ID_CAL_STATUS, g.last_cal, utf8_to_wide(g_calendar.status()));
    {
        VocabSnapshot vs = g_vocab.snapshot();
        std::wstring l1, l2;
        if (!vs.loaded) {
            l1 = L"未加载词表（请点击「浏览...」选择 CSV 文件）";
        } else {
            wchar_t vbuf[256];
            swprintf(vbuf, 256, L"第 %d/%d 组 · %d/%d · %ls%ls · %ls %ls — %ls",
                     vs.cur_group, vs.group_count, vs.cur_in_group, vs.cur_group_len,
                     vs.phase == 1 ? L"例句阶段" : L"单词阶段",
                     vs.paused ? L"（已暂停）" : L"",
                     utf8_to_wide(vs.current.word).c_str(),
                     utf8_to_wide(vs.current.phonetic).c_str(),
                     utf8_to_wide(vs.current.meaning).c_str());
            l1 = vbuf;
            if (!vs.current.example_en.empty()) {
                l2 = utf8_to_wide(vs.current.example_en + (vs.current.example_cn.empty() ? "" : "  " + vs.current.example_cn));
            } else {
                l2 = L"（暂无例句）";
            }
        }
        set_text_if_changed(ID_V_LIVE1, g.last_v1, l1);
        set_text_if_changed(ID_V_LIVE2, g.last_v2, l2);
    }
    if (HWND h = C(ID_OV_PAUSE)) toggle_set(h, g_paused.load());
    RECT r{0, S(kWinH - 90), S(kSide), S(kWinH)};
    InvalidateRect(g.hwnd, &r, FALSE);
}

/* ---------------- 动作 ---------------- */
void send_ai(const AiEvent& ev) {
    std::lock_guard<std::mutex> lk(g_ai_mtx);
    g_ai_event = ev;
    g_ai_pending = true;
}

void on_button(int id, HWND ctl) {
    switch (id) {
    case ID_OV_SYNC: g_request_time_sync.store(true); break;
    case ID_OV_RELOAD: g_request_reload.store(true); break;
    case ID_W_TEST: apply_now(); g_request_test_health.store(1); break;
    case ID_S_TEST: apply_now(); g_request_test_health.store(2); break;
    case ID_M_TEST: {
        apply_now();
        AgentConfig c;
        { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
        send_ai(AiEvent{"need_ok", "Teams", "Teams 来电呼叫", "同事正在语音呼叫你...", c.meeting_invite_style, "purple",
                        c.meeting_invite_anim, c.meeting_invite_dur, c.meeting_invite_sticky});
        break;
    }
    case ID_M_TEST_START: {
        apply_now();
        AgentConfig c;
        { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
        send_ai(AiEvent{"done", "Teams", "Teams 会议已开始", "正在会议中 · ON AIR", c.meeting_start_style, "purple",
                        c.meeting_start_anim, c.meeting_start_dur, false});
        break;
    }
    case ID_CAL_SYNC:
        apply_now();
        g_calendar.sync_now();
        break;
    case ID_B_TEST: {
        apply_now();
        AgentConfig c;
        { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
        send_ai(AiEvent{"done", "Busy", "疯狂工作中！", "手速爆表测试", "anim", "orange", c.busy_anim, 6, false});
        break;
    }
    case ID_P_SYNC: {
        std::string dir = resolve_pet_dir("", false);
        std::lock_guard<std::mutex> lk(g_pet_mtx);
        g_pet_req = 3;
        g_pet_dir = dir;
        break;
    }
    case ID_P_DIR: {
        std::string root = get_pet_packs_root();
        CreateDirectoryW(utf8_to_wide(root).c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", utf8_to_wide(root).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        break;
    }
    case ID_P_RESET: {
        std::lock_guard<std::mutex> lk(g_pet_mtx);
        g_pet_req = 2;
        break;
    }
    case ID_V_BROWSE: {
        wchar_t file[MAX_PATH] = {0};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g.hwnd;
        ofn.lpstrFilter = L"CSV 词表文件 (*.csv)\0*.csv\0所有文件 (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
        if (GetOpenFileNameW(&ofn)) {
            std::string chosen = wide_to_utf8(file);
            sets(ID_V_CSV, chosen);
            apply_now();
            AgentConfig c;
            { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
            refresh_values(c);
        }
        break;
    }
    case ID_V_GPREV:
    case ID_V_GNEXT: {
        apply_now();
        VocabSnapshot vs = g_vocab.snapshot();
        if (vs.group_count > 0) {
            int ng = vs.cur_group + (id == ID_V_GNEXT ? 1 : -1);
            if (ng < 1) ng = vs.group_count;
            if (ng > vs.group_count) ng = 1;
            AgentConfig c;
            { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
            c.vocab_group = ng;
            push_cfg(c);
            refresh_values(c);
            update_live_texts();
        }
        break;
    }
    case ID_V_PREV:
        g_vocab.step(-1, GetTickCount64());
        wake_serial();
        update_live_texts();
        break;
    case ID_V_NEXT:
        g_vocab.step(1, GetTickCount64());
        wake_serial();
        update_live_texts();
        break;
    case ID_V_PAUSE:
        g_vocab.toggle_pause(GetTickCount64());
        wake_serial();
        update_live_texts();
        break;
    case ID_V_OPEN:
        apply_now();
        g_request_vocab_win.store(1);
        wake_serial();
        break;
    case ID_V_CLOSE:
        g_request_vocab_win.store(2);
        wake_serial();
        break;
    case ID_T_SEND: {
        std::string style = drop_value(C(ID_T_STYLE));
        std::string color = drop_value(C(ID_T_COLOR));
        std::string anim = anim_value(C(ID_T_ANIM));
        std::string state = style == "working" ? "working" : (color == "red" ? "error" : (color == "orange" ? "need_ok" : "done"));
        send_ai(AiEvent{state, "Test", sanitize(gets(ID_T_TITLE, "")), sanitize(gets(ID_T_SUB, "")),
                        style == "working" ? "card" : style, color, anim, geti(ID_T_DUR, 8, 1, 600),
                        toggle_get(C(ID_T_STICKY))});
        break;
    }
    case ID_T_CLEAR:
        send_ai(AiEvent{"idle", "Test", "", "", "card", "", "", 0, false});
        break;
    default: (void)ctl; break;
    }
}

void on_click(int id, HWND ctl) {
    bool known = false;
    Kind k = kind_of(ctl, &known);
    if (!known) return;
    if (k == Kind::AnimPick) {
        std::string chosen;
        if (pick_animation(g.hwnd, anim_value(ctl), chosen)) {
            anim_set(ctl, chosen);
            if (id != ID_T_ANIM) apply_now();
        }
        return;
    }
    if (k == Kind::Toggle || k == Kind::Chip || k == Kind::Dropdown) {
        if (!handle_click(ctl)) return;
        if (id == ID_OV_PAUSE) { g_paused.store(toggle_get(ctl)); return; }
        if (id == ID_SYS_AUTOSTART) { set_autostart_enabled(toggle_get(ctl)); return; }
        if (id == ID_P_PACK) {
            std::string name = drop_value(ctl);
            if (!name.empty()) {
                std::string dir = resolve_pet_dir(name, true);
                std::lock_guard<std::mutex> lk(g_pet_mtx);
                g_pet_req = 1;
                g_pet_dir = dir;
            }
            return;
        }
        if (id == ID_T_STYLE || id == ID_T_COLOR || id == ID_T_STICKY) return;
        apply_now();
        return;
    }
    on_button(id, ctl);
}

/* ---------------- 窗口 ---------------- */
void paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    const Theme& t = theme();
    RECT cr{};
    GetClientRect(hwnd, &cr);

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, cr.right, cr.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);

    RECT side{0, 0, S(kSide), cr.bottom};
    RECT content{S(kSide), 0, cr.right, cr.bottom};
    HBRUSH bs = CreateSolidBrush(t.side), bp = CreateSolidBrush(t.panel);
    FillRect(mem, &side, bs);
    FillRect(mem, &content, bp);
    DeleteObject(bs);
    DeleteObject(bp);

    SetBkMode(mem, TRANSPARENT);
    SelectObject(mem, g.fonts.title);
    SetTextColor(mem, t.text);
    RECT brand{S(24), S(24), S(kSide), S(64)};
    DrawTextW(mem, L"AIBOX 伴侣", -1, &brand, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* 侧栏底部：连接状态 */
    bool connected = g_live_connected.load();
    bool paused = g_paused.load();
    COLORREF dot = paused ? RGB(234, 179, 8) : (connected ? t.good : t.bad);
    int cy = cr.bottom - S(36);
    HBRUSH db = CreateSolidBrush(dot);
    HPEN dp = CreatePen(PS_SOLID, 1, dot);
    HGDIOBJ ob = SelectObject(mem, db);
    HGDIOBJ op = SelectObject(mem, dp);
    Ellipse(mem, S(26), cy - S(5), S(36), cy + S(5));
    SelectObject(mem, ob);
    SelectObject(mem, op);
    DeleteObject(db);
    DeleteObject(dp);
    SelectObject(mem, g.fonts.small);
    SetTextColor(mem, t.sub);
    RECT st{S(44), cy - S(12), S(kSide) - S(8), cy + S(12)};
    DrawTextW(mem, paused ? L"已暂停（刷机模式）" : (connected ? L"box 已连接" : L"正在寻找 box"), -1, &st,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    BitBlt(dc, 0, 0, cr.right, cr.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

void rebuild_for_dpi(UINT dpi) {
    int page = g.page;
    destroy_page_controls();
    for (int i = 0; i < PAGE_COUNT; ++i) if (g.nav[i]) { DestroyWindow(g.nav[i]); g.nav[i] = nullptr; }
    if (g.title) { DestroyWindow(g.title); g.title = nullptr; }
    forget_children(g.hwnd);
    g.dpi = dpi;
    make_fonts(g.fonts, dpi);
    g.page = -1;
    build_chrome();
    switch_page(page < 0 ? PAGE_OVERVIEW : page);
}

void close_window(HWND hwnd) {
    if (g.apply_pending) apply_now(); /* 把还在防抖等待中的编辑内容写入配置 */
    DestroyWindow(hwnd);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint(hwnd);
        return 0;
    case WM_DRAWITEM:
        draw_item(reinterpret_cast<const DRAWITEMSTRUCT*>(lp), g.fonts);
        return TRUE;
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wp);
        HWND c = reinterpret_cast<HWND>(lp);
        const Theme& t = theme();
        SetBkColor(dc, t.panel);
        SetTextColor(dc, g_accent_labels.count(c) ? t.accent : (g_sub_labels.count(c) ? t.sub : t.text));
        return reinterpret_cast<LRESULT>(brush_panel());
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = reinterpret_cast<HDC>(wp);
        const Theme& t = theme();
        SetBkColor(dc, t.ctrl);
        SetTextColor(dc, t.text);
        return reinterpret_cast<LRESULT>(brush_ctrl());
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        HWND ctl = reinterpret_cast<HWND>(lp);
        if (id == IDCANCEL) { close_window(hwnd); return 0; }
        if (code == EN_CHANGE && !g.loading && ctl) { schedule_apply(); return 0; }
        if (code == BN_CLICKED && ctl) {
            if (id >= static_cast<int>(ID_NAV) && id < static_cast<int>(ID_NAV) + static_cast<int>(PAGE_COUNT)) { switch_page(id - static_cast<int>(ID_NAV)); return 0; }
            on_click(id, ctl);
        }
        return 0;
    }
    case WM_TIMER:
        if (wp == IDT_APPLY) apply_now();
        else if (wp == IDT_LIVE) update_live_texts();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            AgentConfig c;
            { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
            refresh_values(c);
        }
        return 0;
    case WM_DPICHANGED: {
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        rebuild_for_dpi(HIWORD(wp));
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (lp && lstrcmpW(reinterpret_cast<LPCWSTR>(lp), L"ImmersiveColorSet") == 0) on_system_theme_changed();
        return 0;
    case WM_CLOSE:
        close_window(hwnd);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, IDT_APPLY);
        KillTimer(hwnd, IDT_LIVE);
        forget_children(hwnd);
        free_fonts(g.fonts);
        g_sub_labels.clear();
        g_accent_labels.clear();
        for (int p = 0; p < PAGE_COUNT; ++p) { g.ctrls[p].clear(); g.built[p] = false; g.nav[p] = nullptr; }
        g.title = nullptr;
        g.page = -1;
        g.hwnd = nullptr;
        trim_memory();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void open_settings(int page) {
    if (page < 0 || page >= PAGE_COUNT) page = PAGE_OVERVIEW;
    if (g.hwnd && IsWindow(g.hwnd)) {
        if (IsIconic(g.hwnd)) ShowWindow(g.hwnd, SW_RESTORE);
        switch_page(page);
        SetForegroundWindow(g.hwnd);
        return;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hinst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = LoadIconW(g_hinst, MAKEINTRESOURCEW(101));
        wc.lpszClassName = L"AIBOXSettings2";
        RegisterClassW(&wc);
        registered = true;
    }

    refresh_theme();
    POINT cur{};
    GetCursorPos(&cur);
    HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);

    /* 以光标所在显示器的 DPI 估算首次尺寸，窗口创建后若 DPI 不同由 WM_DPICHANGED 校正 */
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
    g.dpi = dpi;
    make_fonts(g.fonts, dpi);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT wr{0, 0, S(kWinW), S(kWinH)};
    {
        using Fn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
        Fn fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi")));
        if (fn) fn(&wr, style, FALSE, 0, dpi);
        else AdjustWindowRectEx(&wr, style, FALSE, 0);
    }
    int w = wr.right - wr.left, h = wr.bottom - wr.top;
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;

    g.hwnd = CreateWindowExW(0, L"AIBOXSettings2", L"AIBOX 伴侣", style, x, y, w, h, nullptr, nullptr, g_hinst, nullptr);
    if (!g.hwnd) return;
    set_dark_titlebar(g.hwnd, theme().dark);
    g.page = -1;
    build_chrome();
    switch_page(page);
    SetTimer(g.hwnd, IDT_LIVE, 1000, nullptr);
    ShowWindow(g.hwnd, SW_SHOW);
    SetForegroundWindow(g.hwnd);
}

void notify_config_changed() {
    if (!g.hwnd) return;
    AgentConfig c;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        c = g_cfg;
    }
    refresh_values(c);
}

void on_system_theme_changed() {
    refresh_theme();
    if (g.hwnd) {
        set_dark_titlebar(g.hwnd, theme().dark);
        InvalidateRect(g.hwnd, nullptr, TRUE);
        for (HWND h = GetWindow(g.hwnd, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) InvalidateRect(h, nullptr, TRUE);
    }
}

bool pre_translate(MSG* m) {
    return g.hwnd && IsWindow(g.hwnd) && IsDialogMessageW(g.hwnd, m);
}

} // namespace ui
