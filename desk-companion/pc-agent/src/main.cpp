#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbt.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include <algorithm>
#include <atomic>
#include <ctime>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "app_state.h"
#include "config.h"
#include "core_logic.h"
#include "calendar_watcher.h"
#include "http_server.h"
#include "meeting_watcher.h"
#include "pet_importer.h"
#include "serial_link.h"
#include "sys_metrics.h"
#include "ui_api.h"
#include "weather_client.h"

constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_APP_STATUS = WM_APP + 2;
constexpr UINT ID_TRAY_STATUS = 1001;
constexpr UINT ID_TRAY_PAUSE = 1002;
constexpr UINT ID_TRAY_EXIT = CMD_EXIT;
constexpr UINT ID_TRAY_SETTINGS = 1008;

HINSTANCE g_hinst = nullptr;
HWND g_hwnd = nullptr;
NOTIFYICONDATAW g_nid{};

std::atomic<bool> g_running{true};
std::atomic<bool> g_paused{false};
std::atomic<unsigned> g_key_count{0};

/* 实时状态（概览页与托盘面板读取） */
std::atomic<int>  g_live_kps10{0};
std::atomic<int>  g_live_cpu{0};
std::atomic<bool> g_live_busy_shown{false};
std::atomic<bool> g_live_connected{false};

/* 串口线程等待事件：USB 设备插拔或配置重载时立即唤醒，取代固定 Sleep */
HANDLE g_wake_evt = nullptr;
void wake_serial() {
    if (g_wake_evt) SetEvent(g_wake_evt);
}

/* 键鼠采样放在独立线程（隐藏的消息窗口），避免高回报率鼠标的 WM_INPUT 洪流占用界面线程。
 * 只统计次数，不读取按键内容与鼠标位置。 */
std::atomic<HWND> g_input_hwnd{nullptr};
std::atomic<bool> g_input_enabled{false};
constexpr UINT WM_INPUT_TOGGLE = WM_APP + 10;

void register_rawinput(HWND target, bool enable) {
    RAWINPUTDEVICE rid[2]{};
    rid[0].usUsagePage = 0x01;
    rid[0].usUsage = 0x06; /* 键盘 */
    rid[1].usUsagePage = 0x01;
    rid[1].usUsage = 0x02; /* 鼠标 */
    for (auto& r : rid) {
        r.dwFlags = enable ? RIDEV_INPUTSINK : RIDEV_REMOVE;
        r.hwndTarget = enable ? target : nullptr;
    }
    RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE));
}

LRESULT CALLBACK input_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INPUT_TOGGLE:
        register_rawinput(hwnd, wp != 0);
        return 0;
    case WM_INPUT: {
        UINT sz = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, nullptr, &sz, sizeof(RAWINPUTHEADER));
        if (sz > 0 && sz <= 256) {
            alignas(8) BYTE buf[256];
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, buf, &sz, sizeof(RAWINPUTHEADER)) == sz) {
                const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(buf);
                if (ri->header.dwType == RIM_TYPEKEYBOARD && !(ri->data.keyboard.Flags & RI_KEY_BREAK)) {
                    g_key_count.fetch_add(1, std::memory_order_relaxed);
                } else if (ri->header.dwType == RIM_TYPEMOUSE) {
                    /* 鼠标统计按下与滚轮；移动每 250ms 最多计 1 次 */
                    USHORT bf = ri->data.mouse.usButtonFlags;
                    static ULONGLONG last_move_ms = 0;
                    if (bf & (RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN |
                              RI_MOUSE_MIDDLE_BUTTON_DOWN | RI_MOUSE_WHEEL)) {
                        g_key_count.fetch_add(1, std::memory_order_relaxed);
                    } else if (ri->data.mouse.lLastX != 0 || ri->data.mouse.lLastY != 0) {
                        ULONGLONG t = GetTickCount64();
                        if (t - last_move_ms >= 250) {
                            last_move_ms = t;
                            g_key_count.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void input_thread_main(HINSTANCE hinst) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = input_wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"AIBOXInputWnd";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hinst, nullptr);
    if (!hwnd) return;
    g_input_hwnd.store(hwnd);
    if (g_input_enabled.load()) register_rawinput(hwnd, true);
    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    register_rawinput(hwnd, false);
    DestroyWindow(hwnd);
    g_input_hwnd.store(nullptr);
}

void apply_busy_rawinput(bool enable) {
    g_input_enabled.store(enable);
    HWND h = g_input_hwnd.load();
    if (h) PostMessageW(h, WM_INPUT_TOGGLE, enable ? 1 : 0, 0);
}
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
CalendarWatcher g_calendar;
VocabManager g_vocab;
std::atomic<int> g_request_vocab_win{0};

std::mutex g_pet_mtx;
int g_pet_req = 0; /* 0=none, 1=switch(reset+import), 2=reset, 3=append(no reset) */
std::string g_pet_dir;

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
    /* 宠物导入等中间状态不改变连接标志 */
    if (s.rfind("Connected", 0) == 0 || s.rfind("PC Locked", 0) == 0) g_live_connected.store(true);
    else if (s.rfind("Searching", 0) == 0 || s.rfind("Disconnected", 0) == 0 || s.rfind("Paused", 0) == 0) g_live_connected.store(false);
    if (g_hwnd) {
        PostMessageW(g_hwnd, WM_APP_STATUS, 0, 0);
    }
}

void push_cfg(const AgentConfig& updated) {
    std::string old_off_work;
    std::string old_vocab_csv;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        old_off_work = g_cfg.off_work;
        old_vocab_csv = g_cfg.vocab_csv;
        g_cfg = updated;
    }
    save_config(g_ini_path, updated);
    g_meeting_watcher.set_enabled(updated.meeting_enable);
    g_calendar.configure(updated.cal_enable && updated.meeting_enable, updated.cal_url, updated.cal_lead_min);
    apply_busy_rawinput(updated.busy_enable);
    if (old_vocab_csv != updated.vocab_csv) {
        std::string p = updated.vocab_csv.empty() ? VocabManager::default_csv_path(get_exe_dir()) : updated.vocab_csv;
        g_vocab.load_csv(p);
    }
    g_vocab.apply_settings(updated.vocab_group_size, updated.vocab_group,
                           updated.vocab_word_sec, updated.vocab_example_sec,
                           updated.vocab_shuffle, updated.vocab_accent, GetTickCount64());
    if (old_off_work != updated.off_work) g_request_time_sync.store(true); /* 下班时间随时间帧下发到设备 */
    wake_serial();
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
    /* 重启 agent 不应清零提醒计时：10 分钟内重启则接着算 */
    const std::string state_path = get_exe_dir() + "\\state.ini";
    {
        long long saved_at = GetPrivateProfileIntA("health", "saved_at", 0, state_path.c_str());
        long long now_s = static_cast<long long>(std::time(nullptr));
        if (saved_at > 0 && now_s - saved_at >= 0 && now_s - saved_at <= 900) {
            water_work_sec = static_cast<uint32_t>(GetPrivateProfileIntA("health", "water_sec", 0, state_path.c_str()));
            sit_work_sec = static_cast<uint32_t>(GetPrivateProfileIntA("health", "sit_sec", 0, state_path.c_str()));
        }
    }
    DWORD last_state_save = 0;
    uint32_t saved_water = water_work_sec, saved_sit = sit_work_sec;
    int offwork_warned_day = -1;

    core::BusyDetector busy;
    core::NotifyOccupancy occupancy;
    core::Carousel carousel;
    DWORD last_busy_tick = 0;
    DWORD last_cpu_ms = 0;
    DWORD retry_ms = 300; /* 连接失败的退避：300ms 起，翻倍到 2s 封顶；USB 插拔会立即唤醒 */
    int live_cpu = 0;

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
            WaitForSingleObject(g_wake_evt, 250);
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
                retry_ms = 300;
                busy.reset();
                link.send_frame(build_time_frame(cfg_copy));
                last_time_sync = GetTickCount();
                has_sent_sys = false;
                if (cached_weather.valid) {
                    link.send_frame(build_weather_frame(cached_weather));
                }
                if (g_pc_locked.load()) {
                    link.send_frame("{\"t\":\"screen\",\"on\":0}");
                } else {
                    /* 开机/重连时盒子可能还停在上次锁屏的熄屏状态，未锁屏就主动亮屏 */
                    link.send_frame("{\"t\":\"screen\",\"on\":1}");
                }
            } else {
                WaitForSingleObject(g_wake_evt, retry_ms);
                retry_ms = std::min<DWORD>(retry_ms * 2, 2000);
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

        auto forward_ai_event = [&]() {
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
                if (ev.app != "Busy" && ev.state != "working") {
                    /* 通知占屏登记：疯狂工作宠物据此让位 */
                    if (ev.state == "idle") occupancy.clear();
                    else occupancy.on_notification(GetTickCount64(), ev.sticky ? 3600 : (ev.dur > 0 ? ev.dur : 8));
                }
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
        };

        // 锁屏状态下跳过指标/天气采集，并清零喝水与久坐活跃计时（真离席不乱弹）
        if (g_pc_locked.load()) {
            water_work_sec = 0;
            sit_work_sec = 0;
            last_health_tick = now_ms;
            /* 锁屏期间仍转发 AI 通知，设备端会据此亮屏显示 */
            forward_ai_event();
            busy.reset();
            g_live_busy_shown.store(false);
            bool ok = link.poll_read([&](const std::string& json) {
                std::lock_guard<std::mutex> lk(g_state_mtx);
                g_last_event = json.size() > 48 ? json.substr(0, 48) + "..." : json;
            });
            if (!ok) {
                set_status("Disconnected, retrying...");
                WaitForSingleObject(g_wake_evt, 500);
            }
            continue;
        }

        // 0.35 宠物包串口导入 / 恢复内置布丁猫
        int vwin = g_request_vocab_win.exchange(0);
        if (vwin == 1) {
            link.send_frame("{\"t\":\"open\",\"id\":\"vocab\"}");
            g_vocab.mark_dirty();
        } else if (vwin == 2) {
            link.send_frame("{\"t\":\"open\",\"id\":\"overview\"}");
        }
        if (g_vocab.tick(GetTickCount64(), cfg_copy.vocab_enable)) {
            std::string vf = g_vocab.build_json_frame();
            if (!vf.empty()) link.send_frame(vf);
        }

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

        // 0.36 box 页面轮播：按设置的页面与间隔依次下发 open 指令
        {
            std::string next_page;
            if (carousel.tick(GetTickCount64(), cfg_copy.carousel_enable, cfg_copy.carousel_sec, cfg_copy.carousel_pages, next_page)) {
                link.send_frame("{\"t\":\"open\",\"id\":\"" + next_page + "\"}");
                has_sent_sys = false;
            }
        }

        // 0.4 转发本机 HTTP (127.0.0.1:18080/ai & /notify) 推送的 Copilot / Claude 状态
        {
            forward_ai_event();
        }

        // 0.45 疯狂工作：按键鼠键速（可叠加 CPU）让宠物自动弹出；通知优先级更高（判定逻辑见 core_logic.h）
        {
            uint64_t now64 = GetTickCount64();
            bool page_sys = (cur_view == "overview" || cur_view == "monitor" || cur_view == "pet" || cur_view == "desk");
            if (!cfg_copy.busy_enable) {
                if (busy.shown()) link.send_frame("{\"t\":\"ai\",\"state\":\"idle\",\"app\":\"Busy\"}");
                busy.reset();
                g_live_busy_shown.store(false);
            } else if (now_ms - last_busy_tick >= 1000UL) {
                last_busy_tick = now_ms;
                if (cfg_copy.busy_cpu > 0 && !page_sys && now_ms - last_cpu_ms >= 2000UL) {
                    live_cpu = metrics.sample(false).cpu_pct;
                    g_live_cpu.store(live_cpu);
                    last_cpu_ms = now_ms;
                }
                core::BusyParams bp;
                bp.kps = cfg_copy.busy_kps;
                bp.window_sec = cfg_copy.busy_window_sec;
                bp.cpu_pct = cfg_copy.busy_cpu;
                bp.min_show_sec = cfg_copy.busy_min_show_sec;
                bp.exit_sec = cfg_copy.busy_exit_sec;
                auto act = busy.tick(now64, g_key_count.load(), live_cpu, occupancy.active(now64), bp);
                g_live_kps10.store(static_cast<int>(busy.kps() * 10 + 0.5));
                if (act == core::BusyDetector::Action::Show) {
                    std::ostringstream oss;
                    oss << "{\"t\":\"ai\",\"state\":\"done\",\"app\":\"Busy\""
                        << ",\"title\":\"疯狂工作中！\",\"sub\":\"键速 "
                        << static_cast<int>(busy.kps() + 0.5) << " 次/秒  CPU " << live_cpu << "%\""
                        << ",\"style\":\"anim\",\"color\":\"orange\",\"anim\":\"" << cfg_copy.busy_anim
                        << "\",\"sticky\":1}";
                    link.send_frame(oss.str());
                } else if (act == core::BusyDetector::Action::Hide) {
                    link.send_frame("{\"t\":\"ai\",\"state\":\"idle\",\"app\":\"Busy\"}");
                }
                g_live_busy_shown.store(busy.shown());
            }
        }

        auto send_health_notify = [&](const std::string& kind, int mins) {
            const std::string& style = (kind == "water") ? cfg_copy.water_style : cfg_copy.sit_style;
            const std::string& anim  = (kind == "water") ? cfg_copy.water_anim  : cfg_copy.sit_anim;
            int dur = (kind == "water") ? cfg_copy.water_dur_sec : cfg_copy.sit_dur_sec;
            if (dur <= 0) dur = 30;
            bool sticky = (kind == "water") ? cfg_copy.water_sticky : cfg_copy.sit_sticky;
            occupancy.on_notification(GetTickCount64(), sticky ? 600 : dur);
            if (style == "card" || style.empty()) {
                std::ostringstream oss;
                oss << "{\"t\":\"health\",\"kind\":\"" << kind << "\",\"mins\":" << mins << ",\"dur\":" << (sticky ? -1 : dur) << "}";
                link.send_frame(oss.str());
            } else {
                std::ostringstream oss;
                std::string ttl = (kind == "water") ? "该喝口水啦！" : "起来活动一下吧！";
                std::string sub = "已专注 " + std::to_string(mins) + " 分钟，休息一下~";
                std::string col = (kind == "water") ? "blue" : "green";
                oss << "{\"t\":\"ai\",\"state\":\"done\",\"app\":\"Health\""
                    << ",\"title\":\"" << ttl << "\",\"sub\":\"" << sub
                    << "\",\"style\":\"" << style << "\",\"color\":\"" << col
                    << "\",\"anim\":\"" << anim << "\",\"dur\":" << dur
                    << (sticky ? ",\"sticky\":1" : "") << "}";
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

            if (now_ms - last_state_save >= 300000UL &&
                (water_work_sec != saved_water || sit_work_sec != saved_sit)) {
                last_state_save = now_ms;
                saved_water = water_work_sec;
                saved_sit = sit_work_sec;
                WritePrivateProfileStringA("health", "water_sec", std::to_string(water_work_sec).c_str(), state_path.c_str());
                WritePrivateProfileStringA("health", "sit_sec", std::to_string(sit_work_sec).c_str(), state_path.c_str());
                WritePrivateProfileStringA("health", "saved_at", std::to_string(static_cast<long long>(std::time(nullptr))).c_str(), state_path.c_str());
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
            live_cpu = snap.cpu_pct;
            g_live_cpu.store(live_cpu);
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
            if (json.find("\"t\":\"vocab_act\"") != std::string::npos) {
                ULONGLONG tnow = GetTickCount64();
                if (json.find("\"a\":\"prev\"") != std::string::npos) {
                    g_vocab.step(-1, tnow);
                } else if (json.find("\"a\":\"next\"") != std::string::npos) {
                    g_vocab.step(1, tnow);
                } else if (json.find("\"a\":\"toggle\"") != std::string::npos) {
                    g_vocab.toggle_pause(tnow);
                }
                std::string vf = g_vocab.build_json_frame();
                if (!vf.empty()) link.send_frame(vf);
            }
            if (json.find("\"t\":\"view\"") != std::string::npos) {
                auto p = json.find("\"id\":\"");
                if (p != std::string::npos) {
                    p += 6;
                    auto e = json.find('"', p);
                    if (e != std::string::npos) {
                        g_current_view = json.substr(p, e - p);
                        has_sent_sys = false; // 切回主屏时立即刷新一次
                        if (g_current_view == "vocab") g_vocab.mark_dirty();
                    }
                }
            }
        });
        if (!ok) {
            set_status("Disconnected, retrying...");
            WaitForSingleObject(g_wake_evt, 500);
        }
    }

    link.disconnect();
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

void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    std::string status_line;
    {
        std::lock_guard<std::mutex> lk(g_state_mtx);
        status_line = g_status_text;
    }
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, ID_TRAY_STATUS, utf8_to_wide(status_line).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_SETTINGS, L"打开设置");
    AppendMenuW(menu, MF_STRING | (g_paused.load() ? MF_CHECKED : MF_UNCHECKED), ID_TRAY_PAUSE, L"暂停串口（刷机模式）");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_TRAY_EXIT, L"退出");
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
            ui::open_settings(ui::PAGE_OVERVIEW);
        } else if (lp == WM_LBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            ui::show_tray_panel(pt);
        } else if (lp == WM_RBUTTONUP) {
            show_tray_menu(hwnd);
        }
        return 0;
    case WM_APP_STATUS:
        update_tray_tooltip();
        return 0;
    case WM_DEVICECHANGE:
        /* USB 设备插拔：唤醒串口线程立即重新探测，不用等退避计时 */
        if (wp == DBT_DEVNODES_CHANGED) wake_serial();
        return TRUE;
    case WM_SETTINGCHANGE:
        if (lp && lstrcmpW(reinterpret_cast<LPCWSTR>(lp), L"ImmersiveColorSet") == 0) ui::on_system_theme_changed();
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_TRAY_SETTINGS:
            ui::open_settings(ui::PAGE_OVERVIEW);
            break;
        case ID_TRAY_PAUSE:
            g_paused.store(!g_paused.load());
            break;
        case ID_TRAY_EXIT:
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

int WINAPI WinMain(HINSTANCE hinst, HINSTANCE, LPSTR, int) {
    g_hinst = hinst;
    g_wake_evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AIBOX_DeskCompanion_Agent");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    g_ini_path = get_exe_dir() + "\\config.ini";
    g_cfg = load_config(g_ini_path);
    {
        std::string vpath = g_cfg.vocab_csv.empty()
            ? VocabManager::default_csv_path(get_exe_dir())
            : g_cfg.vocab_csv;
        g_vocab.load_csv(vpath);
        g_vocab.apply_settings(g_cfg.vocab_group_size, g_cfg.vocab_group,
                               g_cfg.vocab_word_sec, g_cfg.vocab_example_sec,
                               g_cfg.vocab_shuffle, g_cfg.vocab_accent, GetTickCount64());
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = L"AIBOXAgentTrayWnd";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"AIBOX Agent", WS_OVERLAPPED,
        0, 0, 0, 0, nullptr, nullptr, hinst, nullptr);
    WTSRegisterSessionNotification(g_hwnd, NOTIFY_FOR_THIS_SESSION);
    g_input_enabled.store(g_cfg.busy_enable);
    std::thread input_thread(input_thread_main, hinst);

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
            if (action.rfind("vocab_", 0) == 0) {
                std::string va = action.substr(6);
                ULONGLONG tnow = GetTickCount64();
                if (va == "open") {
                    g_request_vocab_win.store(1);
                    wake_serial();
                } else if (va == "close") {
                    g_request_vocab_win.store(2);
                    wake_serial();
                } else if (va == "next") {
                    g_vocab.step(1, tnow);
                    wake_serial();
                } else if (va == "prev") {
                    g_vocab.step(-1, tnow);
                    wake_serial();
                } else if (va == "toggle") {
                    g_vocab.toggle_pause(tnow);
                    wake_serial();
                } else if (va == "group" && !arg.empty()) {
                    int ng = std::atoi(arg.c_str());
                    if (ng >= 1) {
                        AgentConfig c;
                        { std::lock_guard<std::mutex> lk(g_state_mtx); c = g_cfg; }
                        c.vocab_group = ng;
                        push_cfg(c);
                    }
                }
                std::string f = g_vocab.build_json_frame();
                return f.empty() ? "{\"loaded\":false}" : f;
            }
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
    auto meeting_cb = [](const MeetingEvent& mev) {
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
            std::string start_sub = sanitize_json_str(mev.title);
            if (start_sub.empty() || start_sub.find("会议已开始") != std::string::npos) start_sub = "正在会议中 · ON AIR";
            if (start_sub.size() > 36) start_sub = start_sub.substr(0, 36);
            std::lock_guard<std::mutex> lk(g_ai_mtx);
            g_ai_event = AiEvent{
                "done", mev.app,
                mev.app + " 会议已开始", start_sub,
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
    };
    g_meeting_watcher.start_window_hook(meeting_cb);
    g_calendar.start(meeting_cb);
    g_calendar.configure(g_cfg.cal_enable && g_cfg.meeting_enable, g_cfg.cal_url, g_cfg.cal_lead_min);

    std::thread worker(worker_loop);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (ui::pre_translate(&msg)) continue; /* 设置窗口的 Tab / Esc 等对话框按键 */
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_meeting_watcher.stop_window_hook();
    g_calendar.stop();
    g_running.store(false);
    wake_serial();
    if (worker.joinable()) {
        worker.join();
    }
    if (HWND ih = g_input_hwnd.load()) PostMessageW(ih, WM_QUIT, 0, 0);
    if (input_thread.joinable()) input_thread.join();

    CloseHandle(g_wake_evt);
    CloseHandle(mutex);
    return 0;
}
