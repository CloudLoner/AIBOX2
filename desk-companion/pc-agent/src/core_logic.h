#pragma once
/* 与界面、串口无关的纯逻辑：疯狂工作检测、页面轮播、通知占屏仲裁。
 * 时间由调用者传入（毫秒，单调递增），便于用假时钟做单元测试。 */
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace core {

struct BusyParams {
    int kps = 3;           /* 键鼠键速阈值：次/秒 */
    int window_sec = 5;    /* 统计窗口 */
    int cpu_pct = 85;      /* CPU 阈值，0 = 不使用 */
    int min_show_sec = 2;  /* 最短显示时间 */
    int exit_sec = 3;      /* 回落后延迟收起 */
};

class BusyDetector {
public:
    enum class Action { None, Show, Hide };

    void reset() {
        ring_.clear();
        shown_ = false;
        primed_ = false;
        below_since_ = 0;
    }

    /* 每秒调用一次。total_keys 为累计输入次数；notif_active 为通知正占用屏幕。
     * 通知优先：通知出现时宠物让位（不发 Hide，避免关掉通知），通知结束后若仍超标再次 Show。 */
    Action tick(uint64_t now_ms, uint32_t total_keys, int cpu, bool notif_active, const BusyParams& p) {
        if (!primed_) {
            primed_ = true;
            last_total_ = total_keys;
            return Action::None;
        }
        ring_.push_back(total_keys - last_total_);
        last_total_ = total_keys;
        size_t win = static_cast<size_t>(p.window_sec < 1 ? 1 : p.window_sec);
        while (ring_.size() > win) ring_.erase(ring_.begin());
        uint32_t sum = 0;
        for (uint32_t v : ring_) sum += v;
        kps_ = static_cast<double>(sum) / static_cast<double>(ring_.size());

        bool use_cpu = p.cpu_pct > 0;
        bool hit = kps_ >= p.kps || (use_cpu && cpu >= p.cpu_pct);
        bool hold = kps_ >= p.kps * 0.5 || (use_cpu && cpu >= p.cpu_pct - 10);

        if (notif_active) {
            shown_ = false;
            below_since_ = 0;
            return Action::None;
        }
        if (!shown_) {
            if (hit) {
                shown_ = true;
                shown_since_ = now_ms;
                below_since_ = 0;
                return Action::Show;
            }
            return Action::None;
        }
        if (hold) {
            below_since_ = 0;
            return Action::None;
        }
        if (below_since_ == 0) below_since_ = now_ms;
        if (now_ms - below_since_ >= static_cast<uint64_t>(p.exit_sec) * 1000 &&
            now_ms - shown_since_ >= static_cast<uint64_t>(p.min_show_sec) * 1000) {
            shown_ = false;
            return Action::Hide;
        }
        return Action::None;
    }

    bool shown() const { return shown_; }
    double kps() const { return kps_; }

private:
    std::vector<uint32_t> ring_;
    uint32_t last_total_ = 0;
    bool primed_ = false;
    bool shown_ = false;
    double kps_ = 0;
    uint64_t shown_since_ = 0;
    uint64_t below_since_ = 0;
};

class Carousel {
public:
    /* 到时间返回 true 并给出下一页；未启用或不足 2 页时不动作 */
    bool tick(uint64_t now_ms, bool enabled, int interval_sec, const std::string& pages_csv, std::string& out_page) {
        if (!enabled) {
            last_ms_ = now_ms;
            return false;
        }
        std::vector<std::string> pages;
        std::stringstream ss(pages_csv);
        std::string tok;
        while (std::getline(ss, tok, ',')) {
            if (!tok.empty()) pages.push_back(tok);
        }
        if (pages.size() < 2) return false;
        uint64_t gap = static_cast<uint64_t>(interval_sec < 3 ? 3 : interval_sec) * 1000;
        if (now_ms - last_ms_ < gap) return false;
        last_ms_ = now_ms;
        idx_ = (idx_ + 1) % pages.size();
        out_page = pages[idx_];
        return true;
    }

private:
    uint64_t last_ms_ = 0;
    size_t idx_ = 0;
};

/* 通知占屏仲裁：任何通知的优先级都高于疯狂工作宠物与轮播 */
class NotifyOccupancy {
public:
    void on_notification(uint64_t now_ms, int seconds) { until_ms_ = now_ms + static_cast<uint64_t>(seconds) * 1000; }
    void clear() { until_ms_ = 0; }
    bool active(uint64_t now_ms) const { return now_ms < until_ms_; }

private:
    uint64_t until_ms_ = 0;
};

} // namespace core
