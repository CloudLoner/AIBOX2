#pragma once
#include <string>

#include "meeting_watcher.h"

/* 订阅 ICS 日历（Outlook 网页版「发布日历」链接），在会议开始时间（及可选的提前量）触发提醒。
 * 独立后台线程：每 15 分钟拉取一次，每 15 秒检查一次，空闲开销可忽略。 */
class CalendarWatcher {
public:
    ~CalendarWatcher();
    void start(MeetingEventCallback cb);
    void stop();
    void configure(bool enable, const std::string& url, int lead_min);
    /* 供设置页显示：最近一次同步状态，如 "已同步 12 个日程" / "同步失败" */
    std::string status();
    void sync_now();
};
