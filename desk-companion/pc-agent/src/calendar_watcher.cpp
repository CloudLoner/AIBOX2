#include "calendar_watcher.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "calendar_ics.h"

namespace {

std::mutex g_mtx;
bool g_enable = false;
std::string g_url;
int g_lead_min = 0;
bool g_dirty = true; /* 配置变化，立即重新拉取 */
std::string g_status = "未启用";
MeetingEventCallback g_cb;

std::thread g_thread;
std::atomic<bool> g_stop{false};
HANDLE g_evt = nullptr;

long long local_now_epoch(long long& utc_offset) {
    TIME_ZONE_INFORMATION tzi{};
    DWORD r = GetTimeZoneInformation(&tzi);
    long bias = tzi.Bias;
    if (r == TIME_ZONE_ID_DAYLIGHT) bias += tzi.DaylightBias;
    else if (r == TIME_ZONE_ID_STANDARD) bias += tzi.StandardBias;
    utc_offset = -static_cast<long long>(bias) * 60;
    return static_cast<long long>(std::time(nullptr)) + utc_offset;
}

bool http_get(std::string url, std::string& body) {
    if (url.rfind("webcal://", 0) == 0) url = "https://" + url.substr(9);
    std::wstring w(url.begin(), url.end());
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {0}, path[2048] = {0};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;  uc.dwUrlPathLength = 2048;
    wchar_t extra[2048] = {0};
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &uc)) return false;
    std::wstring full_path = std::wstring(path) + extra;

    HINTERNET s = WinHttpOpen(L"AIBOX-Agent/2.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                              WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 8000, 8000, 15000, 15000);
    bool ok = false;
    HINTERNET c = WinHttpConnect(s, host, uc.nPort, 0);
    if (c) {
        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET r = WinHttpOpenRequest(c, L"GET", full_path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (r) {
            if (WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(r, nullptr)) {
                DWORD code = 0, sz = sizeof(code);
                WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
                if (code == 200) {
                    DWORD avail = 0;
                    ok = true;
                    while (WinHttpQueryDataAvailable(r, &avail) && avail > 0) {
                        size_t old = body.size();
                        body.resize(old + avail);
                        DWORD got = 0;
                        if (!WinHttpReadData(r, body.data() + old, avail, &got)) { ok = false; break; }
                        body.resize(old + got);
                        if (body.size() > 8u * 1024 * 1024) break;
                    }
                }
            }
            WinHttpCloseHandle(r);
        }
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(s);
    return ok;
}

void set_status(const std::string& s) {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_status = s;
}

void run() {
    std::vector<ics::Event> events;
    std::vector<ics::Occurrence> occ;
    std::set<std::string> fired;
    ULONGLONG last_fetch = 0, last_expand = 0;

    while (!g_stop.load()) {
        bool enable, dirty;
        std::string url;
        int lead;
        MeetingEventCallback cb;
        {
            std::lock_guard<std::mutex> lk(g_mtx);
            enable = g_enable; url = g_url; lead = g_lead_min; dirty = g_dirty; cb = g_cb;
            g_dirty = false;
        }
        ULONGLONG tick = GetTickCount64();
        if (!enable || url.empty()) {
            set_status(enable ? "请填写日历链接" : "未启用");
            events.clear(); occ.clear();
            last_fetch = 0;
        } else {
            long long off = 0;
            long long now = local_now_epoch(off);
            if (dirty || last_fetch == 0 || tick - last_fetch > 15ULL * 60 * 1000) {
                last_fetch = tick;
                std::string body;
                if (http_get(url, body)) {
                    events = ics::parse(body, off);
                    last_expand = 0;
                    set_status("已同步 " + std::to_string(events.size()) + " 个日程");
                } else {
                    set_status("同步失败，请检查链接/网络");
                    last_fetch = tick - 14ULL * 60 * 1000; /* 1 分钟后重试 */
                }
            }
            if (last_expand == 0 || tick - last_expand > 5ULL * 60 * 1000) {
                last_expand = tick;
                occ = ics::expand(events, now - 3600, now + 26 * 3600, off);
                std::string st = "已同步 " + std::to_string(events.size()) + " 个日程";
                for (const auto& o : occ) {
                    if (o.t >= now) {
                        long long sod = ((o.t % 86400) + 86400) % 86400;
                        char hm[16];
                        std::snprintf(hm, sizeof(hm), "%02d:%02d", static_cast<int>(sod / 3600), static_cast<int>(sod % 3600 / 60));
                        st += (o.t / 86400 != now / 86400 ? "，下一个 明天 " : "，下一个 ") + std::string(hm) + " " + o.summary.substr(0, 24);
                        break;
                    }
                }
                set_status(st);
            }
            for (const auto& o : occ) {
                if (cb) {
                    std::string key = o.uid + "@" + std::to_string(o.t);
                    if (lead > 0 && now >= o.t - lead * 60 && now < o.t && !fired.count("i" + key)) {
                        fired.insert("i" + key);
                        cb(MeetingEvent{"Teams", "invite", o.summary});
                    }
                    if (now >= o.t && now < o.t + 120 && !fired.count("s" + key)) {
                        fired.insert("s" + key);
                        cb(MeetingEvent{"Teams", "start", o.summary});
                    }
                }
            }
            if (fired.size() > 500) fired.clear();
        }
        WaitForSingleObject(g_evt, 15000);
    }
}

} // namespace

CalendarWatcher::~CalendarWatcher() { stop(); }

void CalendarWatcher::start(MeetingEventCallback cb) {
    stop();
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_cb = std::move(cb);
    }
    g_stop = false;
    g_evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_thread = std::thread(run);
}

void CalendarWatcher::stop() {
    if (!g_thread.joinable()) return;
    g_stop = true;
    SetEvent(g_evt);
    g_thread.join();
    CloseHandle(g_evt);
    g_evt = nullptr;
}

void CalendarWatcher::configure(bool enable, const std::string& url, int lead_min) {
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        if (g_enable == enable && g_url == url && g_lead_min == lead_min) return;
        g_enable = enable; g_url = url; g_lead_min = lead_min; g_dirty = true;
    }
    if (g_evt) SetEvent(g_evt);
}

void CalendarWatcher::sync_now() {
    {
        std::lock_guard<std::mutex> lk(g_mtx);
        g_dirty = true;
        g_status = "同步中…";
    }
    if (g_evt) SetEvent(g_evt);
}

std::string CalendarWatcher::status() {
    std::lock_guard<std::mutex> lk(g_mtx);
    return g_status;
}
