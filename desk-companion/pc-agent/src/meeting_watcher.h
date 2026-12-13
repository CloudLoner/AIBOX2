#pragma once
#include <functional>
#include <string>

struct MeetingEvent {
    std::string app;   /* "Teams" | "飞书" */
    std::string kind;  /* "invite" (会议邀请/来电/提醒) | "start" (会议已开始) | "end" (会议已结束) */
    std::string title; /* 原始窗口标题或摘要 (UTF-8) */
};

using MeetingEventCallback = std::function<void(const MeetingEvent&)>;

class MeetingWatcher {
public:
    MeetingWatcher() = default;
    ~MeetingWatcher();

    /* 在主 UI 线程（消息循环线程）启动 SetWinEventHook，0% 轮询 CPU */
    bool start_window_hook(MeetingEventCallback cb);
    void stop_window_hook();

    /* 在工作线程每 3 秒调用一次：通过 Core Audio 检测 Teams/飞书 麦克风占用（精确判断会议开始与结束） */
    void poll_mic_session();

    /* 允许/暂停触发（配合 config.ini meeting_enable） */
    void set_enabled(bool en);

private:
    bool enabled_ = true;
    void* hook_show_ = nullptr;
    void* hook_name_ = nullptr;
    std::string active_mic_app_; /* 当前正在开会占用麦克风的应用: "" | "Teams" | "飞书" */
};
