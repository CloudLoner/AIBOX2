#include "meeting_watcher.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <oleacc.h>

#include <algorithm>
#include <cctype>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace {

/* 专用钩子线程：全系统 WinEvent 回调不再占用 UI 消息循环 */
HANDLE g_hook_thread = nullptr;
DWORD g_hook_tid = 0;

DWORD WINAPI hook_thread_proc(LPVOID param);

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

/* pid -> exe 名缓存（仅在钩子线程使用）。避免每个窗口事件都 OpenProcess；TTL 兜底 PID 复用。 */
std::string cached_exe_name(DWORD pid) {
    static std::unordered_map<DWORD, std::pair<std::string, DWORD>> cache;
    DWORD now = GetTickCount();
    auto it = cache.find(pid);
    if (it != cache.end() && (now - it->second.second) < 60000UL) return it->second.first;
    if (cache.size() > 1024) cache.clear();
    std::string exe = get_exe_name_by_pid(pid);
    cache[pid] = {exe, now};
    return exe;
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

/* 读取窗口内所有文本（MSAA）。Teams 新版「xxx started the meeting」横幅标题只有 "Microsoft Teams"，正文要从控件树取 */
void acc_collect(IAccessible* acc, int depth, int& budget, std::wstring& out) {
    if (!acc || depth > 8 || budget <= 0) return;
    --budget;
    VARIANT self;
    VariantInit(&self);
    self.vt = VT_I4;
    self.lVal = CHILDID_SELF;
    BSTR name = nullptr;
    if (SUCCEEDED(acc->get_accName(self, &name)) && name) {
        out.append(name, SysStringLen(name));
        out.push_back(L'\n');
        SysFreeString(name);
    }
    long cnt = 0;
    if (FAILED(acc->get_accChildCount(&cnt)) || cnt <= 0 || cnt > 64) return;
    VARIANT kids[64];
    long got = 0;
    if (FAILED(AccessibleChildren(acc, 0, cnt, kids, &got))) return;
    for (long i = 0; i < got; ++i) {
        if (kids[i].vt == VT_DISPATCH && kids[i].pdispVal) {
            IAccessible* child = nullptr;
            if (SUCCEEDED(kids[i].pdispVal->QueryInterface(IID_IAccessible, reinterpret_cast<void**>(&child))) && child) {
                acc_collect(child, depth + 1, budget, out);
                child->Release();
            }
        } else if (kids[i].vt == VT_I4) {
            BSTR cn = nullptr;
            if (SUCCEEDED(acc->get_accName(kids[i], &cn)) && cn) {
                out.append(cn, SysStringLen(cn));
                out.push_back(L'\n');
                SysFreeString(cn);
            }
        }
        VariantClear(&kids[i]);
    }
}

std::wstring uia_collect_text(HWND hwnd) {
    std::wstring out;
    IAccessible* root = nullptr;
    if (SUCCEEDED(AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, IID_IAccessible, reinterpret_cast<void**>(&root))) && root) {
        int budget = 200;
        acc_collect(root, 0, budget, out);
        root->Release();
    }
    return out;
}

void CALLBACK win_event_proc(HWINEVENTHOOK, DWORD, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (!hwnd || idObject != OBJID_WINDOW || idChild != CHILDID_SELF) return;
    if (!IsWindowVisible(hwnd)) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    std::string exe = cached_exe_name(pid);
    if (exe.empty()) return;

    /* 先按进程名做廉价过滤：与会议无关的进程不再读取窗口标题（跨进程 WM_GETTEXT 可能阻塞） */
    std::string app = classify_meeting_app(exe);
    bool is_toast_host = (exe == "shellexperiencehost.exe" || exe == "applicationframehost.exe");
    if (app.empty() && !is_toast_host) return;

    wchar_t wtitle[256] = {0};
    int tlen = GetWindowTextW(hwnd, wtitle, ARRAYSIZE(wtitle));

    /* Teams / 飞书 进程里的小型顶层窗口（弹出横幅）：标题不含会议关键词，读正文判断「会议已开始」 */
    if (!app.empty() && GetAncestor(hwnd, GA_ROOT) == hwnd) {
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        int w = rc.right - rc.left, h = rc.bottom - rc.top;
        static DWORD last_scan = 0;
        DWORD tick = GetTickCount();
        if (w > 150 && h > 80 && w <= 800 && h <= 600 && tick - last_scan >= 800UL) {
            last_scan = tick;
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::wstring body = uia_collect_text(hwnd);
            /* Chromium 首次被读取时才构建无障碍树，需稍等后重读 */
            for (int retry = 0; retry < 4 && body.find_first_not_of(L" \n") == std::wstring::npos; ++retry) {
                Sleep(400);
                body = uia_collect_text(hwnd);
            }
            if (hr == S_OK || hr == S_FALSE) CoUninitialize();
            std::wstring low = to_lower_w(body);
            static const wchar_t* kStartBody[] = {
                L"started the meeting", L"started a meeting", L"is starting", L"开始了会议", L"开始会议",
                L"会议已开始", L"发起了会议", L"发起了视频会议", L"started the call",
                L"starts now", L"starting now", L"is about to start", L"会议开始", L"现在开始", L"已开始"
            };
            static const wchar_t* kInviteBody[] = {
                L"starts in", L"will start", L"meeting reminder", L"minutes", L"分钟后", L"即将开始", L"会议提醒"
            };
            if (!contains_any_w(body, low, kStartBody, ARRAYSIZE(kStartBody)) &&
                contains_any_w(body, low, kInviteBody, ARRAYSIZE(kInviteBody))) {
                DWORD& last = (app == "Teams") ? g_last_invite_teams : g_last_invite_feishu;
                if (last == 0 || (tick - last) >= 45000UL) {
                    last = tick;
                    emit_event(app, "invite", wide_to_utf8_mw(body.substr(0, body.find(L'\n', body.find(L'\n') + 1))));
                }
                return;
            }
            if (contains_any_w(body, low, kStartBody, ARRAYSIZE(kStartBody))) {
                DWORD& last = (app == "Teams") ? g_last_start_teams : g_last_start_feishu;
                if (last == 0 || (tick - last) >= 60000UL) {
                    last = tick;
                    emit_event(app, "start", wide_to_utf8_mw(body.substr(0, body.find(L'\n', body.find(L'\n') + 1))));
                }
                return;
            }
        }
    }
    if (tlen <= 0) return;
    std::wstring wt(wtitle, tlen);
    std::wstring wt_low = to_lower_w(wt);

    /* 兼容 Windows 系统 Toast 通知窗口（如新版本 Teams/飞书 走系统通知） */
    if (app.empty()) {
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

DWORD WINAPI hook_thread_proc(LPVOID param) {
    HANDLE ready = static_cast<HANDLE>(param);
    MSG msg{};
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE); /* 先建立线程消息队列 */
    HWINEVENTHOOK h_show = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, win_event_proc,
                                           0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    HWINEVENTHOOK h_name = SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, nullptr, win_event_proc,
                                           0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SetEvent(ready);
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (h_show) UnhookWinEvent(h_show);
    if (h_name) UnhookWinEvent(h_name);
    return 0;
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
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ready) return false;
    g_hook_thread = CreateThread(nullptr, 0, hook_thread_proc, ready, 0, &g_hook_tid);
    if (!g_hook_thread) {
        CloseHandle(ready);
        return false;
    }
    WaitForSingleObject(ready, 3000);
    CloseHandle(ready);
    return true;
}

void MeetingWatcher::stop_window_hook() {
    if (g_hook_thread) {
        PostThreadMessageW(g_hook_tid, WM_QUIT, 0, 0);
        WaitForSingleObject(g_hook_thread, 2000);
        CloseHandle(g_hook_thread);
        g_hook_thread = nullptr;
        g_hook_tid = 0;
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
