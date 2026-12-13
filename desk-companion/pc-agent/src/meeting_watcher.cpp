#include "meeting_watcher.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

#include <algorithm>
#include <cctype>
#include <mutex>
#include <string>

namespace {

std::mutex g_mw_mtx;
MeetingEventCallback g_mw_cb;
bool g_mw_enabled = true;
DWORD g_last_invite_teams = 0;
DWORD g_last_invite_feishu = 0;
DWORD g_last_start_teams = 0;
DWORD g_last_start_feishu = 0;

std::string to_lower_ascii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string wide_to_utf8_mw(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::string get_exe_name_by_pid(DWORD pid) {
    if (pid == 0) return "";
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return "";
    wchar_t buf[MAX_PATH] = {0};
    DWORD sz = MAX_PATH;
    std::string res;
    if (QueryFullProcessImageNameW(hp, 0, buf, &sz)) {
        std::wstring full(buf, sz);
        auto pos = full.find_last_of(L"\\/");
        std::wstring base = (pos == std::wstring::npos) ? full : full.substr(pos + 1);
        res = to_lower_ascii(wide_to_utf8_mw(base));
    }
    CloseHandle(hp);
    return res;
}

/* 识别进程属于 Teams 还是飞书 */
std::string classify_meeting_app(const std::string& exe_lower) {
    if (exe_lower == "ms-teams.exe" || exe_lower == "teams.exe" || exe_lower == "msteams.exe") {
        return "Teams";
    }
    if (exe_lower == "feishu.exe" || exe_lower == "lark.exe") {
        return "飞书";
    }
    return "";
}

bool contains_any_w(const std::wstring& hay, const std::wstring& hay_low, const wchar_t* const* keys, size_t cnt) {
    for (size_t i = 0; i < cnt; ++i) {
        if (hay.find(keys[i]) != std::wstring::npos || hay_low.find(keys[i]) != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

std::wstring to_lower_w(std::wstring w) {
    for (wchar_t& c : w) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return w;
}

void emit_event(const std::string& app, const std::string& kind, const std::string& title) {
    MeetingEventCallback cb;
    {
        std::lock_guard<std::mutex> lk(g_mw_mtx);
        if (!g_mw_enabled || !g_mw_cb) return;
        cb = g_mw_cb;
    }
    cb(MeetingEvent{app, kind, title});
}

void CALLBACK win_event_proc(HWINEVENTHOOK, DWORD, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (!IsWindowVisible(hwnd)) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::string exe = get_exe_name_by_pid(pid);
    if (exe.empty()) return;

    wchar_t wtitle[256] = {0};
    int tlen = GetWindowTextW(hwnd, wtitle, ARRAYSIZE(wtitle));
    if (tlen <= 0) return;
    std::wstring wt(wtitle, tlen);
    std::wstring wt_low = to_lower_w(wt);

    std::string app = classify_meeting_app(exe);

    /* 兼容 Windows 系统 Toast 通知窗口（如新版本 Teams/飞书 走系统通知） */
    if (app.empty() && (exe == "shellexperiencehost.exe" || exe == "applicationframehost.exe")) {
        if (wt_low.find(L"teams") != std::wstring::npos) app = "Teams";
        else if (wt.find(L"飞书") != std::wstring::npos || wt_low.find(L"lark") != std::wstring::npos ||
                 wt_low.find(L"feishu") != std::wstring::npos) app = "飞书";
    }
    if (app.empty()) return;

    /* 1. 别人语音/视频来电（单聊 Call / 群呼叫）关键词（优先级最高） */
    static const wchar_t* kCallKeys[] = {
        L"来电", L"呼叫", L"正在呼叫", L"打来", L"语音通话", L"视频通话", L"音频通话",
        L"语音来电", L"视频来电", L"电话", L"邀请你语音", L"邀请你视频", L"邀请你进行",
        L"向你发起", L"incoming call", L"is calling", L"calling...", L"call from",
        L"voice call", L"video call", L"audio call", L"ringing"
    };

    /* 2. 会议邀请 / 日程即将开始提醒关键词 */
    static const wchar_t* kInviteKeys[] = {
        L"邀请", L"会议提醒", L"即将开始", L"日程提醒", L"加入会议", L"会议邀请",
        L"incoming", L"invite", L"invitation", L"meeting reminder", L"starts in",
        L"join meeting", L"calendar reminder"
    };

    /* 3. 会议开始窗口关键词（排除主聊天窗口本身） */
    static const wchar_t* kStartKeys[] = {
        L"视频会议", L"语音会议", L"会议中", L"通话中", L"正在通话",
        L"meeting in progress", L"call in progress", L"meeting | microsoft teams"
    };

    DWORD now = GetTickCount();
    if (contains_any_w(wt, wt_low, kCallKeys, ARRAYSIZE(kCallKeys))) {
        DWORD& last = (app == "Teams") ? g_last_invite_teams : g_last_invite_feishu;
        if (last == 0 || (now - last) >= 30000UL) {
            last = now;
            emit_event(app, "call", wide_to_utf8_mw(wt));
        }
        return;
    }

    if (contains_any_w(wt, wt_low, kInviteKeys, ARRAYSIZE(kInviteKeys))) {
        DWORD& last = (app == "Teams") ? g_last_invite_teams : g_last_invite_feishu;
        if (last == 0 || (now - last) >= 45000UL) {
            last = now;
            emit_event(app, "invite", wide_to_utf8_mw(wt));
        }
        return;
    }

    if (contains_any_w(wt, wt_low, kStartKeys, ARRAYSIZE(kStartKeys))) {
        DWORD& last = (app == "Teams") ? g_last_start_teams : g_last_start_feishu;
        if (last == 0 || (now - last) >= 60000UL) {
            last = now;
            emit_event(app, "start", wide_to_utf8_mw(wt));
        }
    }
}

/* 查询当前正在占用系统麦克风（AudioSessionStateActive）的 Teams / 飞书进程 */
std::string detect_active_mic_meeting_app() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool com_inited = (hr == S_OK || hr == S_FALSE);

    std::string found;
    IMMDeviceEnumerator* pEnum = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                   __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&pEnum))) && pEnum) {
        IMMDevice* pDev = nullptr;
        if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(eCapture, eCommunications, &pDev)) && pDev) {
            IAudioSessionManager2* pMgr = nullptr;
            if (SUCCEEDED(pDev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                         reinterpret_cast<void**>(&pMgr))) && pMgr) {
                IAudioSessionEnumerator* pSessEnum = nullptr;
                if (SUCCEEDED(pMgr->GetSessionEnumerator(&pSessEnum)) && pSessEnum) {
                    int cnt = 0;
                    pSessEnum->GetCount(&cnt);
                    for (int i = 0; i < cnt && found.empty(); ++i) {
                        IAudioSessionControl* pCtrl = nullptr;
                        if (SUCCEEDED(pSessEnum->GetSession(i, &pCtrl)) && pCtrl) {
                            AudioSessionState st = AudioSessionStateInactive;
                            if (SUCCEEDED(pCtrl->GetState(&st)) && st == AudioSessionStateActive) {
                                IAudioSessionControl2* pCtrl2 = nullptr;
                                if (SUCCEEDED(pCtrl->QueryInterface(__uuidof(IAudioSessionControl2),
                                                                    reinterpret_cast<void**>(&pCtrl2))) && pCtrl2) {
                                    DWORD pid = 0;
                                    if (SUCCEEDED(pCtrl2->GetProcessId(&pid)) && pid != 0) {
                                        std::string app = classify_meeting_app(get_exe_name_by_pid(pid));
                                        if (!app.empty()) found = app;
                                    }
                                    pCtrl2->Release();
                                }
                            }
                            pCtrl->Release();
                        }
                    }
                    pSessEnum->Release();
                }
                pMgr->Release();
            }
            pDev->Release();
        }
        pEnum->Release();
    }

    if (com_inited) CoUninitialize();
    return found;
}

} // namespace

MeetingWatcher::~MeetingWatcher() {
    stop_window_hook();
}

bool MeetingWatcher::start_window_hook(MeetingEventCallback cb) {
    stop_window_hook();
    {
        std::lock_guard<std::mutex> lk(g_mw_mtx);
        g_mw_cb = std::move(cb);
        g_mw_enabled = enabled_;
    }
    hook_show_ = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, win_event_proc,
                                 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    hook_name_ = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, win_event_proc,
                                 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    return (hook_show_ != nullptr || hook_name_ != nullptr);
}

void MeetingWatcher::stop_window_hook() {
    if (hook_show_) {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook_show_));
        hook_show_ = nullptr;
    }
    if (hook_name_) {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook_name_));
        hook_name_ = nullptr;
    }
}

void MeetingWatcher::set_enabled(bool en) {
    enabled_ = en;
    std::lock_guard<std::mutex> lk(g_mw_mtx);
    g_mw_enabled = en;
}

void MeetingWatcher::poll_mic_session() {
    if (!enabled_) return;
    std::string now_app = detect_active_mic_meeting_app();
    if (!now_app.empty() && now_app != active_mic_app_) {
        active_mic_app_ = now_app;
        DWORD now = GetTickCount();
        DWORD& last = (now_app == "Teams") ? g_last_start_teams : g_last_start_feishu;
        if (last == 0 || (now - last) >= 60000UL) {
            last = now;
            emit_event(now_app, "start", now_app + " 会议已开始");
        }
    } else if (now_app.empty() && !active_mic_app_.empty()) {
        std::string ended = active_mic_app_;
        active_mic_app_.clear();
        emit_event(ended, "end", ended + " 会议已结束");
    }
}
