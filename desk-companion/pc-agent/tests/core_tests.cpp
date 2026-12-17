#include <cstdio>
#include <cstdlib>

#include "../src/calendar_ics.h"
#include "../src/core_logic.h"

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond);                  \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)

using core::BusyDetector;
using core::BusyParams;
using Action = BusyDetector::Action;

/* 模拟 1 秒一次的调用；keys_per_sec 为每秒新增输入数 */
static Action step(BusyDetector& d, uint64_t& t, uint32_t& total, uint32_t keys_per_sec, int cpu,
                   bool notif, const BusyParams& p) {
    t += 1000;
    total += keys_per_sec;
    return d.tick(t, total, cpu, notif, p);
}

static void test_busy_show_and_hide() {
    BusyParams p;
    p.kps = 3; p.window_sec = 3; p.cpu_pct = 0; p.min_show_sec = 2; p.exit_sec = 3;
    BusyDetector d;
    uint64_t t = 100000;
    uint32_t total = 0;
    CHECK(step(d, t, total, 0, 0, false, p) == Action::None);  /* 初始化帧 */
    CHECK(step(d, t, total, 1, 0, false, p) == Action::None);  /* 1 键/秒，低于阈值 */
    CHECK(step(d, t, total, 9, 0, false, p) == Action::Show);  /* 窗口平均 (1+9)/2 ≥ 3 */
    CHECK(d.shown());
    CHECK(step(d, t, total, 9, 0, false, p) == Action::None);  /* 保持，不重复 Show */
    /* 停手：窗口内仍有高值，先保持；回落到阈值一半以下并持续 exit_sec 才收起 */
    int hides = 0;
    for (int i = 0; i < 10; ++i) {
        if (step(d, t, total, 0, 0, false, p) == Action::Hide) ++hides;
    }
    CHECK(hides == 1);
    CHECK(!d.shown());
}

static void test_busy_min_show() {
    BusyParams p;
    p.kps = 2; p.window_sec = 1; p.cpu_pct = 0; p.min_show_sec = 5; p.exit_sec = 1;
    BusyDetector d;
    uint64_t t = 0; uint32_t total = 0;
    step(d, t, total, 0, 0, false, p);
    CHECK(step(d, t, total, 10, 0, false, p) == Action::Show);
    /* exit_sec 只有 1 秒，但最短显示 5 秒：4 秒内不应收起 */
    for (int i = 0; i < 4; ++i) CHECK(step(d, t, total, 0, 0, false, p) != Action::Hide);
    bool hid = false;
    for (int i = 0; i < 6; ++i) hid |= (step(d, t, total, 0, 0, false, p) == Action::Hide);
    CHECK(hid);
}

static void test_busy_cpu_or() {
    BusyParams p;
    p.kps = 100; p.window_sec = 3; p.cpu_pct = 85; p.min_show_sec = 1; p.exit_sec = 2;
    BusyDetector d;
    uint64_t t = 0; uint32_t total = 0;
    step(d, t, total, 0, 10, false, p);
    CHECK(step(d, t, total, 0, 90, false, p) == Action::Show);       /* 仅 CPU 超标也触发 */
    CHECK(step(d, t, total, 0, 80, false, p) == Action::None);       /* 80 ≥ 85-10，仍保持 */
    int hides = 0;
    for (int i = 0; i < 6; ++i) hides += (step(d, t, total, 0, 20, false, p) == Action::Hide);
    CHECK(hides == 1);
}

static void test_busy_notification_priority() {
    BusyParams p;
    p.kps = 2; p.window_sec = 1; p.cpu_pct = 0; p.min_show_sec = 1; p.exit_sec = 1;
    BusyDetector d;
    uint64_t t = 0; uint32_t total = 0;
    step(d, t, total, 0, 0, false, p);
    CHECK(step(d, t, total, 10, 0, false, p) == Action::Show);
    /* 通知来了：宠物让位，不发 Hide（否则会关掉通知），也不会在通知期间重新 Show */
    for (int i = 0; i < 4; ++i) CHECK(step(d, t, total, 10, 0, true, p) == Action::None);
    CHECK(!d.shown());
    /* 通知结束且仍在高强度输入：重新 Show */
    CHECK(step(d, t, total, 10, 0, false, p) == Action::Show);
}

static void test_busy_disabled_reset() {
    BusyParams p;
    BusyDetector d;
    uint64_t t = 0; uint32_t total = 0;
    step(d, t, total, 0, 0, false, p);
    step(d, t, total, 50, 0, false, p);
    d.reset();
    CHECK(!d.shown());
    /* reset 后首次调用只做基线，不会把历史累计误当成键速 */
    total += 100000;
    CHECK(d.tick(t + 1000, total, 0, false, p) == Action::None);
}

static void test_carousel() {
    core::Carousel c;
    std::string page;
    CHECK(!c.tick(1000, false, 5, "overview,clock", page));          /* 未启用 */
    CHECK(!c.tick(2000, true, 5, "overview", page));                 /* 不足 2 页 */
    CHECK(!c.tick(3000, true, 5, "overview,clock,monitor", page));   /* 未到间隔 */
    CHECK(c.tick(8100, true, 5, "overview,clock,monitor", page) && page == "clock");
    CHECK(!c.tick(9000, true, 5, "overview,clock,monitor", page));
    CHECK(c.tick(13200, true, 5, "overview,clock,monitor", page) && page == "monitor");
    CHECK(c.tick(18300, true, 5, "overview,clock,monitor", page) && page == "overview");
    CHECK(!c.tick(19000, true, 1, "a,b", page));                     /* 间隔下限 3 秒 */
    CHECK(c.tick(22000, true, 1, "a,b", page));
}

static void test_notify_occupancy() {
    core::NotifyOccupancy n;
    CHECK(!n.active(0));
    n.on_notification(1000, 5);
    CHECK(n.active(5999));
    CHECK(!n.active(6000));
    n.on_notification(10000, 30);
    n.clear();
    CHECK(!n.active(10001));
}

static void test_ics() {
    const long long off = 8 * 3600;
    std::string txt =
        "BEGIN:VCALENDAR\r\n"
        "BEGIN:VEVENT\r\nUID:a\r\nSUMMARY:Standup\\, team\r\n"
        "DTSTART;TZID=China Standard Time:20260105T093000\r\n"
        "RRULE:FREQ=WEEKLY;BYDAY=MO,WE;INTERVAL=1\r\n"
        "EXDATE;TZID=China Standard Time:20260916T093000\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:a\r\nSUMMARY:Moved\r\nRECURRENCE-ID;TZID=China Standard Time:20261216T093000\r\n"
        "DTSTART;TZID=China Standard Time:20261216T110000\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:b\r\nSUMMARY:One\r\n DShot\r\nDTSTART:20261215T020000Z\r\nEND:VEVENT\r\n"
        "BEGIN:VEVENT\r\nUID:c\r\nSUMMARY:Daily3\r\nDTSTART:20261214T080000\r\nRRULE:FREQ=DAILY;COUNT=3\r\nEND:VEVENT\r\n"
        "END:VCALENDAR\r\n";
    auto ev = ics::parse(txt, off);
    CHECK(ev.size() == 4);
    long long d14 = ics::days_from_civil(2026, 12, 14) * 86400;
    auto occ = ics::expand(ev, d14, d14 + 4 * 86400, off);
    /* 12/14 周一 09:30、08:00(Daily3)；12/15 10:00(UTC 换算) 与 08:00；12/16 周三被改到 11:00；12/16 08:00 */
    bool has_mon = false, has_utc = false, has_moved = false, has_orig_wed = false;
    int daily = 0;
    for (auto& o : occ) {
        if (o.uid == "a" && o.t == d14 + 9 * 3600 + 1800) has_mon = true;
        if (o.uid == "b" && o.t == d14 + 86400 + 10 * 3600) has_utc = (o.summary == "OneDShot");
        if (o.uid == "a" && o.t == d14 + 2 * 86400 + 11 * 3600) has_moved = true;
        if (o.uid == "a" && o.t == d14 + 2 * 86400 + 9 * 3600 + 1800) has_orig_wed = true;
        if (o.uid == "c") ++daily;
    }
    CHECK(has_mon);
    CHECK(has_utc);
    CHECK(has_moved);
    CHECK(!has_orig_wed);
    CHECK(daily == 3);
}

int main() {
    test_ics();
    test_busy_show_and_hide();
    test_busy_min_show();
    test_busy_cpu_or();
    test_busy_notification_priority();
    test_busy_disabled_reset();
    test_carousel();
    test_notify_occupancy();
    if (g_fail == 0) std::printf("PASS: all core logic tests\n");
    return g_fail == 0 ? 0 : 1;
}
