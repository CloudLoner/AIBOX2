#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include <algorithm>
#include <atomic>
#include <ctime>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "config.h"
#include "http_server.h"
#include "meeting_watcher.h"
#include "pet_importer.h"
#include "serial_link.h"
#include "sys_metrics.h"
#include "weather_client.h"

namespace {

constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT ID_TRAY_STATUS = 1001;
constexpr UINT ID_TRAY_PAUSE = 1002;
constexpr UINT ID_TRAY_SYNC_TIME = 1003;
constexpr UINT ID_TRAY_RELOAD = 1004;
constexpr UINT ID_TRAY_EXIT = 1005;
constexpr UINT ID_TRAY_TEST_WATER = 1006;
constexpr UINT ID_TRAY_TEST_SIT = 1007;
constexpr UINT ID_TRAY_SETTINGS = 1008;
constexpr UINT ID_TRAY_PET_IMPORT = 1009;
constexpr UINT ID_TRAY_PET_RESET = 1010;
constexpr UINT ID_TRAY_PET_OPEN_DIR = 1011;
constexpr UINT ID_TRAY_TEST_CARD  = 1012;
constexpr UINT ID_TRAY_TEST_FLASH = 1013;
constexpr UINT ID_TRAY_TEST_ANIM  = 1014;
constexpr UINT ID_TRAY_OPEN_TEST  = 1015;
constexpr UINT ID_TRAY_AUTOSTART  = 1016;
constexpr UINT ID_TRAY_PACK_BASE  = 1100;
constexpr UINT ID_TRAY_PACK_MAX  = 1131;

/* 设置窗口控件 ID（Tab 0: 常规与健康设置，Tab 1: 通知测试页面） */
constexpr int IDC_TAB_GENERAL  = 2000;
constexpr int IDC_TAB_TEST     = 2001;
constexpr int IDC_EDIT_WATER   = 2002;
constexpr int IDC_CMB_W_STYLE  = 2003;
constexpr int IDC_CMB_W_ANIM   = 2004;
constexpr int IDC_EDIT_W_DUR   = 2016;
constexpr int IDC_EDIT_SIT     = 2005;
constexpr int IDC_CMB_S_STYLE  = 2006;
constexpr int IDC_CMB_S_ANIM   = 2007;
constexpr int IDC_EDIT_S_DUR   = 2017;
constexpr int IDC_CHK_MEETING  = 2018;
constexpr int IDC_CMB_MI_STYLE = 2019;
constexpr int IDC_CMB_MI_ANIM  = 2020;
constexpr int IDC_EDIT_MI_DUR  = 2021;
constexpr int IDC_CHK_MI_STICK = 2022;
constexpr int IDC_CMB_MS_STYLE = 2023;
constexpr int IDC_CMB_MS_ANIM  = 2024;
constexpr int IDC_EDIT_MS_DUR  = 2025;
constexpr int IDC_BTN_TEST_MC  = 2026;
constexpr int IDC_CHK_AUTOSTART = 2027;
constexpr int IDC_EDIT_OFFWARN = 2008;
constexpr int IDC_EDIT_OFFWORK = 2009;
constexpr int IDC_EDIT_CITY    = 2010;
constexpr int IDC_CHK_OFFLINE  = 2011;
constexpr int IDC_BTN_TEST_W   = 2012;
constexpr int IDC_BTN_TEST_S   = 2013;
constexpr int IDC_BTN_SAVE     = 2014;
constexpr int IDC_BTN_CANCEL   = 2015;

/* 独立测试页面控件 ID */
constexpr int IDC_T_CMB_STYLE  = 2101;
constexpr int IDC_T_CMB_COLOR  = 2102;
constexpr int IDC_T_CMB_ANIM   = 2103;
constexpr int IDC_T_EDIT_TITLE = 2104;
constexpr int IDC_T_EDIT_SUB   = 2105;
constexpr int IDC_T_EDIT_DUR   = 2106;
constexpr int IDC_T_CHK_STICKY = 2107;
constexpr int IDC_T_BTN_SEND   = 2108;
constexpr int IDC_T_BTN_CLEAR  = 2109;

std::vector<HWND> g_tab0_ctrls;
std::vector<HWND> g_tab1_ctrls;
int g_settings_tab = 0;

struct AnimChoice {
    std::string value;
    std::wstring label;
};
std::vector<AnimChoice> g_anim_choices;

constexpr const char* kNotifyStyles[] = { "card", "flash", "anim" };
constexpr const wchar_t* kNotifyStyleLabels[] = { L"文字弹窗 (card)", L"闪烁通知 (flash)", L"动画通知 (anim)" };

constexpr const char* kTestStyles[] = { "card", "flash", "anim", "working" };
constexpr const wchar_t* kTestStyleLabels[] = {
    L"文字弹窗 (card)", L"闪烁通知 (flash)", L"动画通知 (anim)", L"顶部胶囊 (working)"
};

constexpr const char* kColors[] = { "blue", "green", "orange", "red", "purple", "pink" };
constexpr const wchar_t* kColorLabels[] = {
    L"蓝色 (blue)", L"绿色 (green)", L"橙色 (orange)", L"红色 (red)", L"紫色 (purple)", L"粉色 (pink)"
};

constexpr const char* kAllAnims[] = {
    "water", "rest", "message", "celebrate",
    "call", "confirm", "success", "alert", "delivery", "build",
    "happy", "ai", "offwork", "hot", "dizzy", "coding", "idle"
};
constexpr const wchar_t* kAllAnimLabels[] = {
    L"water (喝水提醒)", L"rest (起身/拉伸/充电)", L"message (消息/信封)", L"celebrate (听歌/庆祝)",
    L"call (来电/会议)", L"confirm (审批/确认)", L"success (任务成功)", L"alert (紧急告警)",
    L"delivery (外卖/快递)", L"build (编译/构建)",
    L"happy (开心)", L"ai (AI打气)", L"offwork (下班)", L"hot (过热)",
    L"dizzy (眩晕)", L"coding (搬砖)", L"idle (发呆)"
};

HINSTANCE g_hinst = nullptr;
HWND g_hwnd = nullptr;
HWND g_settings_hwnd = nullptr;
HWND g_test_hwnd = nullptr;
HFONT g_ui_font = nullptr;
NOTIFYICONDATAW g_nid{};

std::atomic<bool> g_running{true};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_pc_locked{false};
std::atomic<int>  g_screen_req{-1}; /* -1=none, 0=off, 1=on */
std::atomic<bool> g_request_time_sync{false};
std::atomic<bool> g_request_reload{false};
std::atomic<int>  g_request_test_health{0}; /* 0=none, 1=water, 2=sit */

std::mutex g_state_mtx;
std::string g_status_text = "Searching AIBOX...";
std::string g_last_event = "-";
std::string g_current_view = "overview";
AgentConfig g_cfg;
std::string g_ini_path;

std::mutex g_ai_mtx;
bool g_ai_pending = false;
AiEvent g_ai_event{};
MeetingWatcher g_meeting_watcher;

std::mutex g_pet_mtx;
int g_pet_req = 0; /* 0=none, 1=switch(reset+import), 2=reset, 3=append(no reset) */
std::string g_pet_dir;
std::vector<std::string> g_tray_packs;

struct PetPackInfo {
    std::string name;
    int file_count = 0;
};

std::string get_pet_packs_root() {
    return get_exe_dir() + "\\pet-packs";
}

std::wstring get_exe_full_path_w() {
    wchar_t buf[MAX_PATH] = {0};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::wstring(buf, n);
}

bool is_autostart_enabled() {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[MAX_PATH + 16] = {0};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    bool ok = (RegQueryValueExW(hk, L"AIBOX_DeskCompanion", nullptr, &type,
                                reinterpret_cast<LPBYTE>(val), &sz) == ERROR_SUCCESS &&
               type == REG_SZ && val[0] != L'\0');
    RegCloseKey(hk);
    return ok;
}

bool set_autostart_enabled(bool enable) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &hk) != ERROR_SUCCESS) {
        return false;
    }
    LSTATUS st = ERROR_SUCCESS;
    if (enable) {
        std::wstring cmd = L"\"" + get_exe_full_path_w() + L"\"";
        st = RegSetValueExW(hk, L"AIBOX_DeskCompanion", 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        st = RegDeleteValueW(hk, L"AIBOX_DeskCompanion");
        if (st == ERROR_FILE_NOT_FOUND) st = ERROR_SUCCESS;
    }
    RegCloseKey(hk);
    return st == ERROR_SUCCESS;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

int count_pet_media_files(const std::string& dir) {
    int cnt = 0;
    WIN32_FIND_DATAW ffd{};
    HANDLE hf = FindFirstFileW(utf8_to_wide(dir + "\\*.*").c_str(), &ffd);
    if (hf == INVALID_HANDLE_VALUE) return 0;
    do {
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string n = wide_to_utf8(ffd.cFileName);
        for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        auto dot = n.find_last_of('.');
        if (dot == std::string::npos) continue;
        std::string ext = n.substr(dot + 1);
        if (ext == "gif" || ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp") cnt++;
    } while (FindNextFileW(hf, &ffd));
    FindClose(hf);
    return cnt;
}

std::vector<PetPackInfo> scan_pet_packs() {
    std::vector<PetPackInfo> packs;
    std::string root = get_pet_packs_root();
    WIN32_FIND_DATAW ffd{};
    HANDLE hf = FindFirstFileW(utf8_to_wide(root + "\\*").c_str(), &ffd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
            std::string name = wide_to_utf8(ffd.cFileName);
            if (name == "." || name == "..") continue;
            PetPackInfo info;
            info.name = name;
            info.file_count = count_pet_media_files(root + "\\" + name);
            packs.push_back(std::move(info));
        } while (FindNextFileW(hf, &ffd));
        FindClose(hf);
    }
    std::sort(packs.begin(), packs.end(), [](const PetPackInfo& a, const PetPackInfo& b) {
        return a.name < b.name;
    });
    return packs;
}

std::string resolve_pet_dir(const std::string& arg, bool update_active) {
    if (arg.rfind("dir:", 0) == 0) {
        return arg.substr(4);
    }
    std::string pack = arg;
    if (pack.empty()) {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        pack = g_cfg.pet_pack;
    } else if (update_active) {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        g_cfg.pet_pack = pack;
        save_config(g_ini_path, g_cfg);
    }
    if (!pack.empty()) {
        return get_pet_packs_root() + "\\" + pack;
    }
    return get_exe_dir() + "\\pet-pack";
}

void update_tray_tooltip() {
    std::string tip;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        tip = "AIBOX Agent - " + g_status_text;
    }
    std::wstring wtip = utf8_to_wide(tip);
    wcsncpy(g_nid.szTip, wtip.c_str(), ARRAYSIZE(g_nid.szTip) - 1);
    g_nid.szTip[ARRAYSIZE(g_nid.szTip) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void set_status(const std::string& s) {
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        g_status_text = s;
    }
    if (g_hwnd) {
        PostMessageW(g_hwnd, WM_APP + 2, 0, 0);
    }
}

std::string build_time_frame(const AgentConfig& cfg) {
    std::time_t now = std::time(nullptr);
    TIME_ZONE_INFORMATION tzi{};
    DWORD tz_res = GetTimeZoneInformation(&tzi);
    long bias_min = tzi.Bias;
    if (tz_res == TIME_ZONE_ID_DAYLIGHT) bias_min += tzi.DaylightBias;
    else if (tz_res == TIME_ZONE_ID_STANDARD) bias_min += tzi.StandardBias;
    long tz_sec = -bias_min * 60;

    std::ostringstream oss;
    oss << "{\"t\":\"time\",\"ts\":" << static_cast<long long>(now)
        << ",\"tz\":" << tz_sec
        << ",\"off_work\":\"" << cfg.off_work << "\"}";
    return oss.str();
}

std::string build_sys_frame(const SysSnapshot& s, bool active) {
    std::ostringstream oss;
    oss << "{\"t\":\"sys\",\"cpu\":" << s.cpu_pct
        << ",\"mem\":" << s.mem_pct
        << ",\"rx\":" << s.rx_kbps
        << ",\"tx\":" << s.tx_kbps
        << ",\"act\":" << (active ? 1 : 0) << "}";
    return oss.str();
}

std::string build_weather_frame(const WeatherData& w) {
    std::ostringstream oss;
    oss << "{\"t\":\"weather\",\"temp\":" << w.temp_c
        << ",\"feels\":" << w.feels_c
        << ",\"humid\":" << w.humid_pct
        << ",\"wind\":" << w.wind_kmh
        << ",\"hi\":" << w.high_c
        << ",\"lo\":" << w.low_c
        << ",\"cond\":\"" << w.cond
        << "\",\"city\":\"" << w.city << "\"}";
    return oss.str();
}

void worker_loop() {
    SerialLink link;
    SysMetrics metrics;
    SysSnapshot last_snap{};
    bool has_sent_sys = false;

    WeatherData cached_weather{};
    DWORD last_time_sync = 0;
    DWORD last_sys_tick = 0;
    DWORD last_weather_tick = 0;
    DWORD last_health_tick = GetTickCount();
    DWORD last_mic_tick = 0;
    uint32_t water_work_sec = 0;
    uint32_t sit_work_sec = 0;
    int offwork_warned_day = -1;

    while (g_running.load()) {
        if (g_request_reload.exchange(false)) {
            AgentConfig fresh = load_config(g_ini_path);
            {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                g_cfg = fresh;
            }
            cached_weather = WeatherData{};
            last_weather_tick = 0;
            link.disconnect();
        }

        if (g_paused.load()) {
            if (link.is_connected()) {
                link.disconnect();
            }
            set_status("Paused (COM released for flashing)");
            Sleep(250);
            continue;
        }

        if (!link.is_connected()) {
            AgentConfig cfg_copy;
            {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                cfg_copy = g_cfg;
            }
            set_status("Searching AIBOX (" + cfg_copy.port + ")...");
            if (link.connect(cfg_copy.port, cfg_copy.baud)) {
                set_status("Connected: " + link.connected_port());
                link.send_frame(build_time_frame(cfg_copy));
                last_time_sync = GetTickCount();
                has_sent_sys = false;
                if (cached_weather.valid) {
                    link.send_frame(build_weather_frame(cached_weather));
                }
                if (g_pc_locked.load()) {
                    link.send_frame("{\"t\":\"screen\",\"on\":0}");
                }
            } else {
                Sleep(1500);
                continue;
            }
        }

        AgentConfig cfg_copy;
        std::string cur_view;
        {
            std::lock_guard<std::mutex> lk(g_state_mtx);
            cfg_copy = g_cfg;
            cur_view = g_current_view;
        }

        DWORD now_ms = GetTickCount();

        // 0. 锁屏/解锁联动：立即下发亮屏/熄屏指令
        int scr_req = g_screen_req.exchange(-1);
        if (scr_req == 0) {
            link.send_frame("{\"t\":\"screen\",\"on\":0}");
            set_status("PC Locked (AIBOX screen off)");
        } else if (scr_req == 1) {
            link.send_frame("{\"t\":\"screen\",\"on\":1}");
            link.send_frame(build_time_frame(cfg_copy));
            last_time_sync = now_ms;
            has_sent_sys = false;
            set_status("Connected: " + link.connected_port());
        }

        // 锁屏状态下跳过指标/天气采集，并清零喝水与久坐活跃计时（真离席不乱弹）
        if (g_pc_locked.load()) {
            water_work_sec = 0;
            sit_work_sec = 0;
            last_health_tick = now_ms;
            bool ok = link.poll_read([&](const std::string& json) {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                g_last_event = json.size() > 48 ? json.substr(0, 48) + "..." : json;
            });
            if (!ok) {
                set_status("Disconnected, retrying...");
                Sleep(1000);
            }
            continue;
        }

        // 0.35 宠物包串口导入 / 恢复内置布丁猫
        {
            int pet_act = 0;
            std::string pdir;
            {
                std::lock_guard<std::mutex> lk(g_pet_mtx);
                pet_act = g_pet_req;
                pdir = g_pet_dir;
                g_pet_req = 0;
                g_pet_dir.clear();
            }
            if (pet_act == 1 || pet_act == 3) {
                if (pdir.empty()) pdir = resolve_pet_dir("", false);
                if (pet_act == 1) {
                    /* 切换整套宠物包：先清空旧槽位再写入新包 */
                    set_status("Switching pet pack...");
                    link.send_frame("{\"t\":\"pet_reset\"}");
                    Sleep(200);
                } else {
                    /* 追加/增量同步：保留已有槽位，仅覆盖或追加新文件 */
                    set_status("Appending pet pack...");
                }
                int cnt = import_pet_pack_dir(link, pdir);
                set_status("Connected: " + link.connected_port() + " (Pet +" + std::to_string(cnt) + ")");
            } else if (pet_act == 2) {
                link.send_frame("{\"t\":\"pet_reset\"}");
                set_status("Connected: " + link.connected_port() + " (Pet reset)");
            }
        }

        // 0.4 转发本机 HTTP (127.0.0.1:18080/ai & /notify) 推送的 Copilot / Claude 状态
        {
            AiEvent ev;
            bool has_ai = false;
            {
                std::lock_guard<std::mutex> lk(g_ai_mtx);
                if (g_ai_pending) {
                    ev = g_ai_event;
                    g_ai_pending = false;
                    has_ai = true;
                }
            }
            if (has_ai) {
                std::ostringstream oss;
                oss << "{\"t\":\"ai\",\"state\":\"" << ev.state
                    << "\",\"app\":\"" << ev.app
                    << "\",\"title\":\"" << ev.title
                    << "\",\"sub\":\"" << ev.sub
                    << "\",\"style\":\"" << (ev.style.empty() ? "card" : ev.style) << "\"";
                if (!ev.color.empty()) oss << ",\"color\":\"" << ev.color << "\"";
                if (!ev.anim.empty())  oss << ",\"anim\":\"" << ev.anim << "\"";
                if (ev.dur > 0)        oss << ",\"dur\":" << ev.dur;
                if (ev.sticky)         oss << ",\"sticky\":1";
                oss << "}";
                link.send_frame(oss.str());
            }
        }

        auto send_health_notify = [&](const std::string& kind, int mins) {
            const std::string& style = (kind == "water") ? cfg_copy.water_style : cfg_copy.sit_style;
            const std::string& anim  = (kind == "water") ? cfg_copy.water_anim  : cfg_copy.sit_anim;
            int dur = (kind == "water") ? cfg_copy.water_dur_sec : cfg_copy.sit_dur_sec;
            if (dur <= 0) dur = 30;
            if (style == "card" || style.empty()) {
                std::ostringstream oss;
                oss << "{\"t\":\"health\",\"kind\":\"" << kind << "\",\"mins\":" << mins << ",\"dur\":" << dur << "}";
                link.send_frame(oss.str());
            } else {
                std::ostringstream oss;
                std::string ttl = (kind == "water") ? "该喝口水啦！" : "起来活动一下吧！";
                std::string sub = "已专注 " + std::to_string(mins) + " 分钟，休息一下~";
                std::string col = (kind == "water") ? "blue" : "green";
                oss << "{\"t\":\"ai\",\"state\":\"done\",\"app\":\"Health\""
                    << ",\"title\":\"" << ttl << "\",\"sub\":\"" << sub
                    << "\",\"style\":\"" << style << "\",\"color\":\"" << col
                    << "\",\"anim\":\"" << anim << "\",\"dur\":" << dur << "}";
                link.send_frame(oss.str());
            }
        };

        // 0.5 托盘/设置窗口手动测试提醒
        int test_req = g_request_test_health.exchange(0);
        if (test_req == 1) {
            int mins = cfg_copy.water_remind_min > 0 ? cfg_copy.water_remind_min : 30;
            send_health_notify("water", mins);
        } else if (test_req == 2) {
            int mins = cfg_copy.sit_remind_min > 0 ? cfg_copy.sit_remind_min : 45;
            send_health_notify("sit", mins);
        }

        // 0.55 每 3 秒检查一次 Teams / 飞书 麦克风会话（精确感知会议开始与结束，<0.1ms）
        if (cfg_copy.meeting_enable && (now_ms - last_mic_tick >= 3000UL)) {
            last_mic_tick = now_ms;
            g_meeting_watcher.poll_mic_session();
        }

        // 0.6 健康与工位节奏：每 5 秒检查一次键鼠真实活跃度（GetLastInputInfo，0% CPU）
        if (now_ms - last_health_tick >= 5000UL) {
            DWORD step_sec = (now_ms - last_health_tick) / 1000UL;
            if (step_sec > 30) step_sec = 5;
            last_health_tick = now_ms;

            LASTINPUTINFO lii{};
            lii.cbSize = sizeof(lii);
            if (GetLastInputInfo(&lii)) {
                DWORD idle_sec = (GetTickCount() - lii.dwTime) / 1000UL;
                if (idle_sec >= 300UL) {
                    /* 超过 5 分钟无操作视为已离席休息，独立清零两路计时 */
                    water_work_sec = 0;
                    sit_work_sec = 0;
                } else if (idle_sec < 180UL) {
                    water_work_sec += step_sec;
                    sit_work_sec += step_sec;
                }
            }

            /* 独立喝水提醒（默认每 30 分钟，可自定义类型与动画） */
            if (cfg_copy.water_remind_min > 0 &&
                water_work_sec >= static_cast<uint32_t>(cfg_copy.water_remind_min) * 60U) {
                int mins = static_cast<int>(water_work_sec / 60U);
                send_health_notify("water", mins);
                water_work_sec = 0;
            }

            /* 独立久坐起身/护眼提醒（默认每 45 分钟，可自定义类型与动画） */
            if (cfg_copy.sit_remind_min > 0 &&
                sit_work_sec >= static_cast<uint32_t>(cfg_copy.sit_remind_min) * 60U) {
                int mins = static_cast<int>(sit_work_sec / 60U);
                send_health_notify("sit", mins);
                sit_work_sec = 0;
            }

            /* 下班前 N 分钟提醒（每日触发一次） */
            if (cfg_copy.off_work_warn_min > 0) {
                int ow_h = 18, ow_m = 30;
                if (sscanf(cfg_copy.off_work.c_str(), "%d:%d", &ow_h, &ow_m) == 2) {
                    SYSTEMTIME st{};
                    GetLocalTime(&st);
                    int remain = (ow_h * 60 + ow_m) - (st.wHour * 60 + st.wMinute);
                    if (remain > 0 && remain <= cfg_copy.off_work_warn_min &&
                        offwork_warned_day != st.wDay) {
                        offwork_warned_day = st.wDay;
                        std::ostringstream oss;
                        oss << "{\"t\":\"health\",\"kind\":\"offwork\",\"mins\":" << remain << "}";
                        link.send_frame(oss.str());
                    }
                }
            }
        }

        // 1. 每小时同步一次时间，或响应手动同步
        if (g_request_time_sync.exchange(false) || (now_ms - last_time_sync > 3600000UL)) {
            link.send_frame(build_time_frame(cfg_copy));
            last_time_sync = now_ms;
        }

        // 2. 视口感知：overview / monitor / pet 时按变更推送
        bool need_sys = (cur_view == "overview" || cur_view == "monitor" || cur_view == "pet" || cur_view == "desk");
        bool need_net = (cur_view == "monitor");
        if (need_sys && (now_ms - last_sys_tick >= 1000UL)) {
            SysSnapshot snap = metrics.sample(need_net);
            LASTINPUTINFO lii{};
            lii.cbSize = sizeof(lii);
            bool user_active = GetLastInputInfo(&lii) && ((GetTickCount() - lii.dwTime) < 5000UL);
            static bool last_active = false;
            if (!has_sent_sys || snap != last_snap || user_active != last_active) {
                link.send_frame(build_sys_frame(snap, user_active));
                last_snap = snap;
                last_active = user_active;
                has_sent_sys = true;
            }
            last_sys_tick = now_ms;
        }

        // 3. 非离线模式下，每 30 分钟拉取一次免 Key 天气（WinHTTP 继承系统代理）
        if (!cfg_copy.offline_mode && (last_weather_tick == 0 || (now_ms - last_weather_tick > 1800000UL))) {
            WeatherData w = fetch_open_meteo(cfg_copy.lat, cfg_copy.lon, cfg_copy.city);
            if (w.valid) {
                cached_weather = w;
                link.send_frame(build_weather_frame(w));
            }
            last_weather_tick = now_ms;
        }

        bool ok = link.poll_read([&](const std::string& json) {
            std::lock_guard<std::mutex> lk(g_state_mtx);
            g_last_event = json.size() > 48 ? json.substr(0, 48) + "..." : json;
            if (json.find("\"t\":\"health_ack\"") != std::string::npos) {
                if (json.find("\"kind\":\"water\"") != std::string::npos) {
                    water_work_sec = 0;
                } else if (json.find("\"kind\":\"sit\"") != std::string::npos) {
                    sit_work_sec = 0;
                } else {
                    water_work_sec = 0;
                    sit_work_sec = 0;
                }
            }
            if (json.find("\"t\":\"view\"") != std::string::npos) {
                auto p = json.find("\"id\":\"");
                if (p != std::string::npos) {
                    p += 6;
                    auto e = json.find('"', p);
                    if (e != std::string::npos) {
                        g_current_view = json.substr(p, e - p);
                        has_sent_sys = false; // 切回主屏时立即刷新一次
                    }
                }
            }
        });
        if (!ok) {
            set_status("Disconnected, retrying...");
            Sleep(1000);
        }
    }

    link.disconnect();
}

std::string get_ctrl_utf8(HWND parent, int id) {
    wchar_t wbuf[128] = {0};
    GetDlgItemTextW(parent, id, wbuf, ARRAYSIZE(wbuf));
    int n = WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, out.data(), n, nullptr, nullptr);
    return out;
}

int get_ctrl_int(HWND parent, int id, int fallback) {
    std::string s = get_ctrl_utf8(parent, id);
    if (s.empty()) return fallback;
    int v = std::atoi(s.c_str());
    return v < 0 ? 0 : v;
}

void switch_settings_tab(int tab) {
    g_settings_tab = tab;
    for (HWND h : g_tab0_ctrls) ShowWindow(h, tab == 0 ? SW_SHOW : SW_HIDE);
    for (HWND h : g_tab1_ctrls) ShowWindow(h, tab == 1 ? SW_SHOW : SW_HIDE);
    if (g_settings_hwnd) {
        EnableWindow(GetDlgItem(g_settings_hwnd, IDC_TAB_GENERAL), tab != 0);
        EnableWindow(GetDlgItem(g_settings_hwnd, IDC_TAB_TEST), tab != 1);
    }
}

int get_combo_idx(HWND parent, int id, int max_cnt) {
    LRESULT idx = SendDlgItemMessageW(parent, id, CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= max_cnt) return 0;
    return static_cast<int>(idx);
}

std::string get_combo_anim_val(HWND parent, int id) {
    int idx = get_combo_idx(parent, id, static_cast<int>(g_anim_choices.size()));
    if (idx >= 0 && idx < static_cast<int>(g_anim_choices.size())) {
        return g_anim_choices[idx].value;
    }
    return "water";
}

void rebuild_anim_choices() {
    g_anim_choices.clear();
    for (size_t i = 0; i < ARRAYSIZE(kAllAnims); ++i) {
        g_anim_choices.push_back({kAllAnims[i], std::wstring(kAllAnimLabels[i]) + L" [轮播]"});
    }
    /* 动态扫描当前激活宠物包里的所有具体动图文件（如 water_2、call_3、coding_5 等全部列出） */
    std::string dir = resolve_pet_dir("", false);
    std::vector<std::string> stems;
    WIN32_FIND_DATAW ffd{};
    HANDLE hf = FindFirstFileW(utf8_to_wide(dir + "\\*.*").c_str(), &ffd);
    if (hf != INVALID_HANDLE_VALUE) {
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
            stems.push_back(stem);
        } while (FindNextFileW(hf, &ffd));
        FindClose(hf);
    }
    std::sort(stems.begin(), stems.end());
    for (const auto& st : stems) {
        bool dup = false;
        for (const auto& c : g_anim_choices) {
            if (c.value == st) { dup = true; break; }
        }
        if (!dup) {
            g_anim_choices.push_back({st, utf8_to_wide(st + " (指定单套)")});
        }
    }
}

void fill_anim_combo(HWND cb, const std::string& sel) {
    int cur_idx = 0;
    for (size_t i = 0; i < g_anim_choices.size(); ++i) {
        SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g_anim_choices[i].label.c_str()));
        if (g_anim_choices[i].value == sel) cur_idx = static_cast<int>(i);
    }
    SendMessageW(cb, CB_SETCURSEL, cur_idx, 0);
}

std::string sanitize_json_str(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (unsigned char c : in) {
        if (c == '"' || c == '\\' || c < 0x20) out.push_back(' ');
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

LRESULT CALLBACK settings_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_TAB_GENERAL:
            switch_settings_tab(0);
            return 0;
        case IDC_TAB_TEST:
            switch_settings_tab(1);
            return 0;
        case IDC_BTN_TEST_W:
        case IDC_BTN_TEST_S: {
            /* 实时按窗口当前选中的类型、动画与时长预览测试（无需先点保存） */
            bool is_water = (LOWORD(wp) == IDC_BTN_TEST_W);
            int mins = get_ctrl_int(hwnd, is_water ? IDC_EDIT_WATER : IDC_EDIT_SIT, is_water ? 30 : 45);
            if (mins <= 0) mins = is_water ? 30 : 45;
            int dur = get_ctrl_int(hwnd, is_water ? IDC_EDIT_W_DUR : IDC_EDIT_S_DUR, 30);
            if (dur <= 0) dur = 30;
            std::string style = kNotifyStyles[get_combo_idx(hwnd, is_water ? IDC_CMB_W_STYLE : IDC_CMB_S_STYLE, 3)];
            std::string anim  = get_combo_anim_val(hwnd, is_water ? IDC_CMB_W_ANIM : IDC_CMB_S_ANIM);
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{
                "done", "Health",
                is_water ? "该喝口水啦！" : "起来活动一下吧！",
                "已专注 " + std::to_string(mins) + " 分钟，休息一下~",
                style, is_water ? "blue" : "green", anim, dur, false
            };
            g_ai_pending = true;
            return 0;
        }
        case IDC_T_BTN_SEND: {
            std::string style = kTestStyles[get_combo_idx(hwnd, IDC_T_CMB_STYLE, 4)];
            std::string color = kColors[get_combo_idx(hwnd, IDC_T_CMB_COLOR, 6)];
            std::string anim  = get_combo_anim_val(hwnd, IDC_T_CMB_ANIM);
            std::string title = sanitize_json_str(get_ctrl_utf8(hwnd, IDC_T_EDIT_TITLE));
            std::string sub   = sanitize_json_str(get_ctrl_utf8(hwnd, IDC_T_EDIT_SUB));
            int dur = get_ctrl_int(hwnd, IDC_T_EDIT_DUR, 8);
            bool sticky = (IsDlgButtonChecked(hwnd, IDC_T_CHK_STICKY) == BST_CHECKED);

            std::string state = (style == "working") ? "working"
                              : (color == "red" ? "error" : (color == "orange" ? "need_ok" : "done"));
            {
                std::lock_guard<std::mutex> lk(g_ai_mtx);
                g_ai_event = AiEvent{state, "Test", title, sub, (style == "working" ? "card" : style), color, anim, dur, sticky};
                g_ai_pending = true;
            }
            return 0;
        }
        case IDC_T_BTN_CLEAR: {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"idle", "Test", "", "", "card", "", "", 0, false};
            g_ai_pending = true;
            return 0;
        }
        case IDC_BTN_TEST_MC: {
            std::string style = kNotifyStyles[get_combo_idx(hwnd, IDC_CMB_MI_STYLE, 3)];
            std::string anim  = get_combo_anim_val(hwnd, IDC_CMB_MI_ANIM);
            int dur = get_ctrl_int(hwnd, IDC_EDIT_MI_DUR, 30);
            if (dur <= 0) dur = 30;
            bool sticky = (IsDlgButtonChecked(hwnd, IDC_CHK_MI_STICK) == BST_CHECKED);
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{
                "need_ok", "Teams", "Teams 来电/邀请测试", "同事正在语音呼叫你...",
                style, "purple", anim, dur, sticky
            };
            g_ai_pending = true;
            return 0;
        }
        case IDC_BTN_SAVE: {
            AgentConfig updated;
            {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                updated = g_cfg;
            }
            updated.water_remind_min = get_ctrl_int(hwnd, IDC_EDIT_WATER, 30);
            updated.water_style = kNotifyStyles[get_combo_idx(hwnd, IDC_CMB_W_STYLE, 3)];
            updated.water_anim  = get_combo_anim_val(hwnd, IDC_CMB_W_ANIM);
            updated.water_dur_sec = get_ctrl_int(hwnd, IDC_EDIT_W_DUR, 30);
            if (updated.water_dur_sec <= 0) updated.water_dur_sec = 30;
            updated.sit_remind_min = get_ctrl_int(hwnd, IDC_EDIT_SIT, 45);
            updated.sit_style = kNotifyStyles[get_combo_idx(hwnd, IDC_CMB_S_STYLE, 3)];
            updated.sit_anim  = get_combo_anim_val(hwnd, IDC_CMB_S_ANIM);
            updated.sit_dur_sec = get_ctrl_int(hwnd, IDC_EDIT_S_DUR, 30);
            if (updated.sit_dur_sec <= 0) updated.sit_dur_sec = 30;
            updated.off_work_warn_min = get_ctrl_int(hwnd, IDC_EDIT_OFFWARN, 10);
            std::string ow = get_ctrl_utf8(hwnd, IDC_EDIT_OFFWORK);
            if (!ow.empty()) updated.off_work = ow;
            std::string city = get_ctrl_utf8(hwnd, IDC_EDIT_CITY);
            if (!city.empty()) updated.city = city;
            updated.offline_mode = (IsDlgButtonChecked(hwnd, IDC_CHK_OFFLINE) == BST_CHECKED);
            updated.meeting_enable = (IsDlgButtonChecked(hwnd, IDC_CHK_MEETING) == BST_CHECKED);
            updated.meeting_invite_style = kNotifyStyles[get_combo_idx(hwnd, IDC_CMB_MI_STYLE, 3)];
            updated.meeting_invite_anim  = get_combo_anim_val(hwnd, IDC_CMB_MI_ANIM);
            updated.meeting_invite_dur   = get_ctrl_int(hwnd, IDC_EDIT_MI_DUR, 30);
            if (updated.meeting_invite_dur <= 0) updated.meeting_invite_dur = 30;
            updated.meeting_invite_sticky = (IsDlgButtonChecked(hwnd, IDC_CHK_MI_STICK) == BST_CHECKED);
            updated.meeting_start_style  = kNotifyStyles[get_combo_idx(hwnd, IDC_CMB_MS_STYLE, 3)];
            updated.meeting_start_anim   = get_combo_anim_val(hwnd, IDC_CMB_MS_ANIM);
            updated.meeting_start_dur    = get_ctrl_int(hwnd, IDC_EDIT_MS_DUR, 30);
            if (updated.meeting_start_dur <= 0) updated.meeting_start_dur = 30;
            g_meeting_watcher.set_enabled(updated.meeting_enable);
            set_autostart_enabled(IsDlgButtonChecked(hwnd, IDC_CHK_AUTOSTART) == BST_CHECKED);

            save_config(g_ini_path, updated);
            {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                g_cfg = updated;
            }
            g_request_time_sync.store(true);
            DestroyWindow(hwnd);
            return 0;
        }
        case IDC_BTN_CANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_tab0_ctrls.clear();
        g_tab1_ctrls.clear();
        g_settings_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void open_settings_window(int initial_tab = 0) {
    if (g_settings_hwnd && IsWindow(g_settings_hwnd)) {
        switch_settings_tab(initial_tab);
        SetForegroundWindow(g_settings_hwnd);
        return;
    }

    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = settings_wnd_proc;
        wc.hInstance = g_hinst;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"AIBOXSettingsWnd";
        RegisterClassW(&wc);
        reg = true;
    }

    if (!g_ui_font) {
        g_ui_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    }

    AgentConfig cur;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        cur = g_cfg;
    }

    int win_w = 600, win_h = 470;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    g_settings_hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"AIBOXSettingsWnd", L"AIBOX 伴侣设置与通知测试",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        sx, sy, win_w, win_h, nullptr, nullptr, g_hinst, nullptr);
    if (!g_settings_hwnd) return;

    g_tab0_ctrls.clear();
    g_tab1_ctrls.clear();

    auto make_ctrl = [&](int tab, const wchar_t* cls, const wchar_t* txt, DWORD style,
                         int x, int y, int w, int h, int id) -> HWND {
        HWND ch = CreateWindowW(cls, txt, WS_CHILD | WS_VISIBLE | style,
                                x, y, w, h, g_settings_hwnd,
                                reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), g_hinst, nullptr);
        SendMessageW(ch, WM_SETFONT, reinterpret_cast<WPARAM>(g_ui_font), TRUE);
        if (tab == 0) g_tab0_ctrls.push_back(ch);
        else if (tab == 1) g_tab1_ctrls.push_back(ch);
        return ch;
    };

    auto fill_combo = [&](HWND cb, const wchar_t* const* labels, const char* const* vals, int cnt, const std::string& sel) {
        int cur_idx = 0;
        for (int i = 0; i < cnt; ++i) {
            SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(labels[i]));
            if (sel == vals[i]) cur_idx = i;
        }
        SendMessageW(cb, CB_SETCURSEL, cur_idx, 0);
    };

    /* 顶部两页切换按钮 */
    make_ctrl(-1, L"BUTTON", L"常规与健康设置", WS_TABSTOP | BS_PUSHBUTTON, 18, 12, 160, 30, IDC_TAB_GENERAL);
    make_ctrl(-1, L"BUTTON", L"通知测试实验室", WS_TABSTOP | BS_PUSHBUTTON, 186, 12, 160, 30, IDC_TAB_TEST);

    rebuild_anim_choices();

    /* ==================== Tab 0: 常规与健康设置 ==================== */
    make_ctrl(0, L"STATIC", L"喝水(分):", 0, 16, 60, 68, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.water_remind_min)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 86, 57, 40, 24, IDC_EDIT_WATER);
    HWND cb_ws = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 132, 57, 136, 140, IDC_CMB_W_STYLE);
    fill_combo(cb_ws, kNotifyStyleLabels, kNotifyStyles, 3, cur.water_style);
    HWND cb_wa = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 274, 57, 184, 260, IDC_CMB_W_ANIM);
    fill_anim_combo(cb_wa, cur.water_anim);
    make_ctrl(0, L"STATIC", L"时长(秒):", 0, 466, 60, 64, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.water_dur_sec)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 532, 57, 42, 24, IDC_EDIT_W_DUR);

    make_ctrl(0, L"STATIC", L"久坐(分):", 0, 16, 98, 68, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.sit_remind_min)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 86, 95, 40, 24, IDC_EDIT_SIT);
    HWND cb_ss = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 132, 95, 136, 140, IDC_CMB_S_STYLE);
    fill_combo(cb_ss, kNotifyStyleLabels, kNotifyStyles, 3, cur.sit_style);
    HWND cb_sa = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 274, 95, 184, 260, IDC_CMB_S_ANIM);
    fill_anim_combo(cb_sa, cur.sit_anim);
    make_ctrl(0, L"STATIC", L"时长(秒):", 0, 466, 98, 64, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.sit_dur_sec)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 532, 95, 42, 24, IDC_EDIT_S_DUR);

    make_ctrl(0, L"STATIC", L"下班前提醒(分):", 0, 18, 138, 110, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.off_work_warn_min)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 132, 135, 60, 24, IDC_EDIT_OFFWARN);
    make_ctrl(0, L"STATIC", L"下班时间 (HH:MM):", 0, 230, 138, 130, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(cur.off_work).c_str(),
              WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 366, 135, 146, 24, IDC_EDIT_OFFWORK);

    make_ctrl(0, L"STATIC", L"天气城市代码:", 0, 18, 178, 110, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(cur.city).c_str(),
              WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 132, 175, 80, 24, IDC_EDIT_CITY);
    make_ctrl(0, L"BUTTON", L"纯离线模式（不请求外网天气）",
              BS_AUTOCHECKBOX | WS_TABSTOP, 230, 175, 250, 24, IDC_CHK_OFFLINE);
    CheckDlgButton(g_settings_hwnd, IDC_CHK_OFFLINE, cur.offline_mode ? BST_CHECKED : BST_UNCHECKED);

    make_ctrl(0, L"BUTTON", L"启用 Teams / 飞书 会议邀请、来电 (Call) 与开始通知（原生监听，0% 轮询）",
              BS_AUTOCHECKBOX | WS_TABSTOP, 18, 214, 550, 24, IDC_CHK_MEETING);
    CheckDlgButton(g_settings_hwnd, IDC_CHK_MEETING, cur.meeting_enable ? BST_CHECKED : BST_UNCHECKED);

    make_ctrl(0, L"STATIC", L"来电/邀请:", 0, 16, 250, 74, 22, 0);
    HWND cb_mis = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 94, 247, 134, 140, IDC_CMB_MI_STYLE);
    fill_combo(cb_mis, kNotifyStyleLabels, kNotifyStyles, 3, cur.meeting_invite_style);
    HWND cb_mia = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 234, 247, 178, 260, IDC_CMB_MI_ANIM);
    fill_anim_combo(cb_mia, cur.meeting_invite_anim);
    make_ctrl(0, L"STATIC", L"秒:", 0, 418, 250, 22, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.meeting_invite_dur)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 442, 247, 36, 24, IDC_EDIT_MI_DUR);
    make_ctrl(0, L"BUTTON", L"手动取消", BS_AUTOCHECKBOX | WS_TABSTOP, 486, 247, 88, 24, IDC_CHK_MI_STICK);
    CheckDlgButton(g_settings_hwnd, IDC_CHK_MI_STICK, cur.meeting_invite_sticky ? BST_CHECKED : BST_UNCHECKED);

    make_ctrl(0, L"STATIC", L"会议开始:", 0, 16, 288, 74, 22, 0);
    HWND cb_mss = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 94, 285, 134, 140, IDC_CMB_MS_STYLE);
    fill_combo(cb_mss, kNotifyStyleLabels, kNotifyStyles, 3, cur.meeting_start_style);
    HWND cb_msa = make_ctrl(0, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 234, 285, 178, 260, IDC_CMB_MS_ANIM);
    fill_anim_combo(cb_msa, cur.meeting_start_anim);
    make_ctrl(0, L"STATIC", L"时长(秒):", 0, 418, 288, 64, 22, 0);
    make_ctrl(0, L"EDIT", utf8_to_wide(std::to_string(cur.meeting_start_dur)).c_str(),
              WS_BORDER | WS_TABSTOP | ES_NUMBER, 484, 285, 42, 24, IDC_EDIT_MS_DUR);

    make_ctrl(0, L"BUTTON", L"开机静默自启（写入当前用户启动项，免管理员/UAC 权限）",
              BS_AUTOCHECKBOX | WS_TABSTOP, 18, 324, 520, 24, IDC_CHK_AUTOSTART);
    CheckDlgButton(g_settings_hwnd, IDC_CHK_AUTOSTART, is_autostart_enabled() ? BST_CHECKED : BST_UNCHECKED);

    make_ctrl(0, L"BUTTON", L"测试喝水",   WS_TABSTOP | BS_PUSHBUTTON,    16,  372, 86,  32, IDC_BTN_TEST_W);
    make_ctrl(0, L"BUTTON", L"测试久坐",   WS_TABSTOP | BS_PUSHBUTTON,    110, 372, 86,  32, IDC_BTN_TEST_S);
    make_ctrl(0, L"BUTTON", L"测试来电",   WS_TABSTOP | BS_PUSHBUTTON,    204, 372, 86,  32, IDC_BTN_TEST_MC);
    make_ctrl(0, L"BUTTON", L"保存并生效", WS_TABSTOP | BS_DEFPUSHBUTTON, 376, 372, 110, 32, IDC_BTN_SAVE);
    make_ctrl(0, L"BUTTON", L"取消",       WS_TABSTOP | BS_PUSHBUTTON,    494, 372, 78,  32, IDC_BTN_CANCEL);

    /* ==================== Tab 1: 独立通知测试页面 ==================== */
    make_ctrl(1, L"STATIC", L"通知类型:", 0, 18, 60, 76, 22, 0);
    HWND cb_ts = make_ctrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 57, 170, 160, IDC_T_CMB_STYLE);
    fill_combo(cb_ts, kTestStyleLabels, kTestStyles, 4, "anim");

    make_ctrl(1, L"STATIC", L"配色主题:", 0, 286, 60, 72, 22, 0);
    HWND cb_tc = make_ctrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 362, 57, 150, 180, IDC_T_CMB_COLOR);
    fill_combo(cb_tc, kColorLabels, kColors, 6, "pink");

    make_ctrl(1, L"STATIC", L"选择动画:", 0, 18, 98, 76, 22, 0);
    HWND cb_ta = make_ctrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 95, 412, 260, IDC_T_CMB_ANIM);
    fill_anim_combo(cb_ta, "water");

    make_ctrl(1, L"STATIC", L"标题文字:", 0, 18, 136, 76, 22, 0);
    make_ctrl(1, L"EDIT", L"自定义通知测试", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 100, 133, 412, 24, IDC_T_EDIT_TITLE);

    make_ctrl(1, L"STATIC", L"副标题:", 0, 18, 174, 76, 22, 0);
    make_ctrl(1, L"EDIT", L"支持全量国标中文、闪烁与动图提醒", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 100, 171, 412, 24, IDC_T_EDIT_SUB);

    make_ctrl(1, L"STATIC", L"持续秒数:", 0, 18, 214, 76, 22, 0);
    make_ctrl(1, L"EDIT", L"30", WS_BORDER | WS_TABSTOP | ES_NUMBER, 100, 211, 60, 24, IDC_T_EDIT_DUR);
    make_ctrl(1, L"BUTTON", L"必须手动按设备键取消 (sticky，永不超时)",
              BS_AUTOCHECKBOX | WS_TABSTOP, 180, 211, 330, 24, IDC_T_CHK_STICKY);

    make_ctrl(1, L"BUTTON", L"立即发送到 AIBOX", WS_TABSTOP | BS_DEFPUSHBUTTON, 18,  298, 180, 32, IDC_T_BTN_SEND);
    make_ctrl(1, L"BUTTON", L"远程关闭当前通知", WS_TABSTOP | BS_PUSHBUTTON,    210, 298, 150, 32, IDC_T_BTN_CLEAR);
    make_ctrl(1, L"BUTTON", L"关闭窗口",         WS_TABSTOP | BS_PUSHBUTTON,    424, 298, 88,  32, IDC_BTN_CANCEL);

    switch_settings_tab(initial_tab);
    SetForegroundWindow(g_settings_hwnd);
}

LRESULT CALLBACK test_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_T_BTN_SEND: {
            std::string style = kTestStyles[get_combo_idx(hwnd, IDC_T_CMB_STYLE, 4)];
            std::string color = kColors[get_combo_idx(hwnd, IDC_T_CMB_COLOR, 6)];
            std::string anim  = get_combo_anim_val(hwnd, IDC_T_CMB_ANIM);
            std::string title = sanitize_json_str(get_ctrl_utf8(hwnd, IDC_T_EDIT_TITLE));
            std::string sub   = sanitize_json_str(get_ctrl_utf8(hwnd, IDC_T_EDIT_SUB));
            int dur = get_ctrl_int(hwnd, IDC_T_EDIT_DUR, 30);
            bool sticky = (IsDlgButtonChecked(hwnd, IDC_T_CHK_STICKY) == BST_CHECKED);
            std::string state = (style == "working") ? "working"
                              : (color == "red" ? "error" : (color == "orange" ? "need_ok" : "done"));
            {
                std::lock_guard<std::mutex> lk(g_ai_mtx);
                g_ai_event = AiEvent{state, "Test", title, sub, (style == "working" ? "card" : style), color, anim, dur, sticky};
                g_ai_pending = true;
            }
            return 0;
        }
        case IDC_T_BTN_CLEAR: {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"idle", "Test", "", "", "card", "", "", 0, false};
            g_ai_pending = true;
            return 0;
        }
        case IDC_BTN_CANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_test_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void open_test_window() {
    if (g_test_hwnd && IsWindow(g_test_hwnd)) {
        SetForegroundWindow(g_test_hwnd);
        return;
    }
    static bool reg_t = false;
    if (!reg_t) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = test_wnd_proc;
        wc.hInstance = g_hinst;
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.lpszClassName = L"AIBOXTestWnd";
        RegisterClassW(&wc);
        reg_t = true;
    }
    if (!g_ui_font) {
        g_ui_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    }

    int win_w = 540, win_h = 330;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;

    g_test_hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME, L"AIBOXTestWnd", L"AIBOX 自定义测试通知",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        sx, sy, win_w, win_h, nullptr, nullptr, g_hinst, nullptr);
    if (!g_test_hwnd) return;

    auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id) -> HWND {
        HWND ch = CreateWindowW(cls, txt, WS_CHILD | WS_VISIBLE | style,
                                x, y, w, h, g_test_hwnd,
                                reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), g_hinst, nullptr);
        SendMessageW(ch, WM_SETFONT, reinterpret_cast<WPARAM>(g_ui_font), TRUE);
        return ch;
    };
    auto fill_cb = [&](HWND cb, const wchar_t* const* labels, const char* const* vals, int cnt, const std::string& sel) {
        int cur_idx = 0;
        for (int i = 0; i < cnt; ++i) {
            SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(labels[i]));
            if (sel == vals[i]) cur_idx = i;
        }
        SendMessageW(cb, CB_SETCURSEL, cur_idx, 0);
    };

    mk(L"STATIC", L"通知类型:", 0, 18, 22, 76, 22, 0);
    HWND cb_ts = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 19, 170, 160, IDC_T_CMB_STYLE);
    fill_cb(cb_ts, kTestStyleLabels, kTestStyles, 4, "anim");

    mk(L"STATIC", L"配色主题:", 0, 286, 22, 72, 22, 0);
    HWND cb_tc = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 362, 19, 150, 180, IDC_T_CMB_COLOR);
    fill_cb(cb_tc, kColorLabels, kColors, 6, "pink");

    rebuild_anim_choices();
    mk(L"STATIC", L"选择动画:", 0, 18, 60, 76, 22, 0);
    HWND cb_ta = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 100, 57, 412, 280, IDC_T_CMB_ANIM);
    fill_anim_combo(cb_ta, "water");

    mk(L"STATIC", L"标题文字:", 0, 18, 98, 76, 22, 0);
    mk(L"EDIT", L"自定义通知测试", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 100, 95, 412, 24, IDC_T_EDIT_TITLE);

    mk(L"STATIC", L"副标题:", 0, 18, 136, 76, 22, 0);
    mk(L"EDIT", L"支持全量国标中文、闪烁与动图提醒", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 100, 133, 412, 24, IDC_T_EDIT_SUB);

    mk(L"STATIC", L"持续秒数:", 0, 18, 176, 76, 22, 0);
    mk(L"EDIT", L"30", WS_BORDER | WS_TABSTOP | ES_NUMBER, 100, 173, 60, 24, IDC_T_EDIT_DUR);
    mk(L"BUTTON", L"必须手动按设备键取消 (sticky，永不超时)",
       BS_AUTOCHECKBOX | WS_TABSTOP, 180, 173, 330, 24, IDC_T_CHK_STICKY);

    mk(L"BUTTON", L"立即发送到 AIBOX", WS_TABSTOP | BS_DEFPUSHBUTTON, 18,  238, 180, 32, IDC_T_BTN_SEND);
    mk(L"BUTTON", L"远程关闭当前通知", WS_TABSTOP | BS_PUSHBUTTON,    210, 238, 150, 32, IDC_T_BTN_CLEAR);
    mk(L"BUTTON", L"关闭",             WS_TABSTOP | BS_PUSHBUTTON,    424, 238, 88,  32, IDC_BTN_CANCEL);

    SetForegroundWindow(g_test_hwnd);
}

void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    std::string status_line;
    std::string evt_line;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        status_line = "Status: " + g_status_text;
        evt_line = "Last RX: " + g_last_event;
    }

    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, ID_TRAY_STATUS, utf8_to_wide(status_line).c_str());
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, ID_TRAY_STATUS + 100, utf8_to_wide(evt_line).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING, ID_TRAY_SETTINGS, L"Settings... (健康/下班设置)");
    AppendMenuW(menu, MF_STRING, ID_TRAY_OPEN_TEST, L"测试通知... (自定义弹窗/闪烁/动画)");

    /* 动态多套宠物包切换子菜单（自动扫描 pet-packs/ 下的所有子目录） */
    HMENU pack_menu = CreatePopupMenu();
    std::string active_pack;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        active_pack = g_cfg.pet_pack;
    }
    auto packs = scan_pet_packs();
    g_tray_packs.clear();
    for (size_t i = 0; i < packs.size() && (ID_TRAY_PACK_BASE + i) <= ID_TRAY_PACK_MAX; ++i) {
        g_tray_packs.push_back(packs[i].name);
        std::string label = packs[i].name + " (" + std::to_string(packs[i].file_count) + ")";
        UINT flags = MF_STRING | (packs[i].name == active_pack ? MF_CHECKED : MF_UNCHECKED);
        AppendMenuW(pack_menu, flags, ID_TRAY_PACK_BASE + static_cast<UINT>(i), utf8_to_wide(label).c_str());
    }
    if (packs.empty()) {
        AppendMenuW(pack_menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, L"(No packs in pet-packs/)");
    }
    AppendMenuW(pack_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(pack_menu, MF_STRING, ID_TRAY_PET_IMPORT, L"Append / Sync Current Pack (追加当前包)");
    AppendMenuW(pack_menu, MF_STRING, ID_TRAY_PET_OPEN_DIR, L"Open pet-packs Folder... (打开目录)");
    AppendMenuW(pack_menu, MF_STRING, ID_TRAY_PET_RESET, L"Reset Built-in Pet (还原内置猫)");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(pack_menu), L"Pet Packs (切换/追加宠物动图)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    UINT pause_flags = MF_STRING | (g_paused.load() ? MF_CHECKED : MF_UNCHECKED);
    AppendMenuW(menu, pause_flags, ID_TRAY_PAUSE, L"Pause Serial (Flash Mode)");
    UINT auto_flags = MF_STRING | (is_autostart_enabled() ? MF_CHECKED : MF_UNCHECKED);
    AppendMenuW(menu, auto_flags, ID_TRAY_AUTOSTART, L"Auto-Start on Login (免UAC开机自启)");
    AppendMenuW(menu, MF_STRING, ID_TRAY_SYNC_TIME, L"Sync Time Now");
    AppendMenuW(menu, MF_STRING, ID_TRAY_RELOAD, L"Reload config.ini");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TRAYICON:
        if (lp == WM_LBUTTONDBLCLK) {
            open_settings_window();
        } else if (lp == WM_RBUTTONUP || lp == WM_LBUTTONUP) {
            show_tray_menu(hwnd);
        }
        return 0;
    case WM_APP + 2:
        update_tray_tooltip();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_TRAY_SETTINGS:
            open_settings_window(0);
            break;
        case ID_TRAY_OPEN_TEST:
            open_test_window();
            break;
        case ID_TRAY_PET_IMPORT: {
            std::string dir = resolve_pet_dir("", false);
            std::lock_guard<std::mutex> lk(g_pet_mtx);
            g_pet_req = 3; /* 追加/增量同步当前包 */
            g_pet_dir = dir;
            break;
        }
        case ID_TRAY_PET_OPEN_DIR: {
            std::string root = get_pet_packs_root();
            CreateDirectoryW(utf8_to_wide(root).c_str(), nullptr);
            ShellExecuteW(nullptr, L"open", utf8_to_wide(root).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case ID_TRAY_PET_RESET: {
            std::lock_guard<std::mutex> lk(g_pet_mtx);
            g_pet_req = 2;
            break;
        }
        default: {
            UINT cmd = LOWORD(wp);
            if (cmd >= ID_TRAY_PACK_BASE && cmd <= ID_TRAY_PACK_MAX) {
                size_t idx = cmd - ID_TRAY_PACK_BASE;
                if (idx < g_tray_packs.size()) {
                    std::string dir = resolve_pet_dir(g_tray_packs[idx], true);
                    std::lock_guard<std::mutex> lk(g_pet_mtx);
                    g_pet_req = 1; /* 切换整套包 */
                    g_pet_dir = dir;
                }
            }
            break;
        }
        case ID_TRAY_PAUSE:
            g_paused.store(!g_paused.load());
            break;
        case ID_TRAY_AUTOSTART:
            set_autostart_enabled(!is_autostart_enabled());
            break;
        case ID_TRAY_SYNC_TIME:
            g_request_time_sync.store(true);
            break;
        case ID_TRAY_TEST_CARD: {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"done", "Build", "编译完成", "文字弹窗通知测试", "card", "green", "", 30, false};
            g_ai_pending = true;
            break;
        }
        case ID_TRAY_TEST_FLASH: {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"need_ok", "Alert", "紧急闪烁提醒", "请立即查看电脑屏幕", "flash", "red", "", 30, false};
            g_ai_pending = true;
            break;
        }
        case ID_TRAY_TEST_ANIM: {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"done", "Pet", "动画通知到达！", "播放专属动图提醒", "anim", "pink", "success", 30, false};
            g_ai_pending = true;
            break;
        }
        case ID_TRAY_TEST_WATER:
            g_request_test_health.store(1);
            break;
        case ID_TRAY_TEST_SIT:
            g_request_test_health.store(2);
            break;
        case ID_TRAY_RELOAD:
            g_request_reload.store(true);
            break;
        case ID_TRAY_EXIT:
            if (g_settings_hwnd && IsWindow(g_settings_hwnd)) DestroyWindow(g_settings_hwnd);
            if (g_test_hwnd && IsWindow(g_test_hwnd)) DestroyWindow(g_test_hwnd);
            DestroyWindow(hwnd);
            break;
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK) {
            g_pc_locked.store(true);
            g_screen_req.store(0);
        } else if (wp == WTS_SESSION_UNLOCK) {
            g_pc_locked.store(false);
            g_screen_req.store(1);
        }
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMSUSPEND) {
            g_pc_locked.store(true);
            g_screen_req.store(0);
        }
        return TRUE;
    case WM_DESTROY:
        WTSUnRegisterSessionNotification(hwnd);
        g_running.store(false);
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace

int WINAPI WinMain(HINSTANCE hinst, HINSTANCE, LPSTR, int) {
    g_hinst = hinst;
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AIBOX_DeskCompanion_Agent");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    g_ini_path = get_exe_dir() + "\\config.ini";
    g_cfg = load_config(g_ini_path);

    WNDCLASSW wc{};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"AIBOXAgentTrayWnd";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"AIBOX Agent", WS_OVERLAPPED,
        0, 0, 0, 0, nullptr, nullptr, hinst, nullptr);
    WTSRegisterSessionNotification(g_hwnd, NOTIFY_FOR_THIS_SESSION);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = static_cast<HICON>(LoadImageW(
        hinst, MAKEINTRESOURCEW(101), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!g_nid.hIcon) {
        g_nid.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    }
    wcsncpy(g_nid.szTip, L"AIBOX Agent", ARRAYSIZE(g_nid.szTip) - 1);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    LocalHttpServer http_srv;
    http_srv.start(
        g_cfg.webhook_port,
        [](const AiEvent& ev) {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = ev;
            g_ai_pending = true;
        },
        [](const std::string& action, const std::string& arg) -> std::string {
            if (action == "list") {
                auto packs = scan_pet_packs();
                std::string active;
                {
                    std::lock_guard<std::mutex> lk(g_state_mtx);
                    active = g_cfg.pet_pack;
                }
                std::ostringstream oss;
                oss << "{\"active\":\"" << active << "\",\"packs\":[";
                for (size_t i = 0; i < packs.size(); ++i) {
                    if (i > 0) oss << ",";
                    oss << "{\"name\":\"" << packs[i].name << "\",\"files\":" << packs[i].file_count << "}";
                }
                oss << "]}";
                return oss.str();
            }
            if (action == "switch") {
                std::string dir = resolve_pet_dir(arg, true);
                std::lock_guard<std::mutex> lk(g_pet_mtx);
                g_pet_req = 1;
                g_pet_dir = dir;
            } else if (action == "append") {
                std::string dir = resolve_pet_dir(arg, false);
                std::lock_guard<std::mutex> lk(g_pet_mtx);
                g_pet_req = 3;
                g_pet_dir = dir;
            } else if (action == "reset") {
                std::lock_guard<std::mutex> lk(g_pet_mtx);
                g_pet_req = 2;
            }
            return "{\"ok\":true}";
        });

    g_meeting_watcher.set_enabled(g_cfg.meeting_enable);
    g_meeting_watcher.start_window_hook([](const MeetingEvent& mev) {
        AgentConfig cfg_snap;
        {
            std::lock_guard<std::mutex> lk(g_state_mtx);
            cfg_snap = g_cfg;
        }
        if (!cfg_snap.meeting_enable) return;
        std::string col = (mev.app == "Teams") ? "purple" : "blue";
        if (mev.kind == "call" || mev.kind == "invite") {
            bool is_call = (mev.kind == "call");
            std::string sub = sanitize_json_str(mev.title);
            if (sub.empty()) sub = is_call ? "有人正在语音/视频呼叫你" : "请查看电脑接受或加入会议";
            if (sub.size() > 36) sub = sub.substr(0, 36);
            int dur = cfg_snap.meeting_invite_dur > 0 ? cfg_snap.meeting_invite_dur : 30;
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{
                "need_ok", mev.app,
                mev.app + (is_call ? " 来电呼叫" : " 会议邀请"), sub,
                cfg_snap.meeting_invite_style.empty() ? "flash" : cfg_snap.meeting_invite_style,
                col, cfg_snap.meeting_invite_anim.empty() ? "call" : cfg_snap.meeting_invite_anim,
                dur, cfg_snap.meeting_invite_sticky
            };
            g_ai_pending = true;
        } else if (mev.kind == "start") {
            int dur = cfg_snap.meeting_start_dur > 0 ? cfg_snap.meeting_start_dur : 30;
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{
                "done", mev.app,
                mev.app + " 会议已开始", "正在会议中 · ON AIR",
                cfg_snap.meeting_start_style.empty() ? "anim" : cfg_snap.meeting_start_style,
                col, cfg_snap.meeting_start_anim.empty() ? "call" : cfg_snap.meeting_start_anim,
                dur, false
            };
            g_ai_pending = true;
        } else if (mev.kind == "end") {
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{"idle", mev.app, "", "", "card", "", "", 0, false};
            g_ai_pending = true;
        }
    });

    std::thread worker(worker_loop);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_meeting_watcher.stop_window_hook();
    http_srv.stop();
    g_running.store(false);
    if (worker.joinable()) {
        worker.join();
    }

    CloseHandle(mutex);
    return 0;
}
