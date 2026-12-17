#pragma once
/* 伴侣内部共享状态与辅助函数声明（定义在 main.cpp）。界面模块只通过这里访问。 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "calendar_watcher.h"
#include "config.h"
#include "http_server.h"
#include "meeting_watcher.h"
#include "vocab_manager.h"

struct PetPackInfo {
    std::string name;
    int file_count = 0;
};

extern HINSTANCE g_hinst;
extern HWND g_hwnd;

extern std::atomic<bool> g_paused;
extern std::atomic<bool> g_pc_locked;
extern std::atomic<bool> g_request_time_sync;
extern std::atomic<bool> g_request_reload;
extern std::atomic<int>  g_request_test_health; /* 0=none, 1=water, 2=sit */

extern std::mutex g_state_mtx;
extern std::string g_status_text;
extern std::string g_last_event;
extern std::string g_current_view;
extern std::string g_ini_path;
extern AgentConfig g_cfg;

extern std::mutex g_ai_mtx;
extern bool g_ai_pending;
extern AiEvent g_ai_event;

extern MeetingWatcher g_meeting_watcher;
extern CalendarWatcher g_calendar;
extern VocabManager g_vocab;
extern std::atomic<int> g_request_vocab_win; /* 0=none, 1=open vocab, 2=close vocab(back to overview) */
void wake_serial();

extern std::mutex g_pet_mtx;
extern int g_pet_req; /* 0=none, 1=switch(reset+import), 2=reset, 3=append(no reset) */
extern std::string g_pet_dir;

/* 实时状态（概览页与托盘面板读取） */
extern std::atomic<int>  g_live_kps10;     /* 键鼠键速 x10 */
extern std::atomic<int>  g_live_cpu;
extern std::atomic<bool> g_live_busy_shown;
extern std::atomic<bool> g_live_connected;

/* 托盘面板发给主窗口的退出命令 */
constexpr UINT CMD_EXIT = 1005;

std::wstring utf8_to_wide(const std::string& s);
std::string wide_to_utf8(const std::wstring& w);
bool is_autostart_enabled();
bool set_autostart_enabled(bool enable);
std::string get_pet_packs_root();
std::string resolve_pet_dir(const std::string& arg, bool update_active);
std::vector<PetPackInfo> scan_pet_packs();
void set_status(const std::string& s);
void apply_busy_rawinput(bool enable);

/* 保存配置并让改动立即生效（写 ini、通知会议监听与键鼠采样线程） */
void push_cfg(const AgentConfig& updated);
