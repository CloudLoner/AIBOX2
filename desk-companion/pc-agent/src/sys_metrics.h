#pragma once
#include <cstdint>

struct SysSnapshot {
    int cpu_pct = 0;       // 0..100
    int mem_pct = 0;       // 0..100
    uint32_t rx_kbps = 0;  // KB/s
    uint32_t tx_kbps = 0;  // KB/s

    bool operator==(const SysSnapshot& o) const {
        return cpu_pct == o.cpu_pct &&
               mem_pct == o.mem_pct &&
               rx_kbps == o.rx_kbps &&
               tx_kbps == o.tx_kbps;
    }
    bool operator!=(const SysSnapshot& o) const { return !(*this == o); }
};

class SysMetrics {
public:
    SysMetrics() = default;
    // 采集一次系统指标；include_net=false 时跳过 GetIfTable2（用于 Overview 页极致省资源）
    SysSnapshot sample(bool include_net = true);

private:
    bool has_prev_cpu_ = false;
    uint64_t prev_idle_ = 0;
    uint64_t prev_kernel_ = 0;
    uint64_t prev_user_ = 0;

    bool has_prev_net_ = false;
    uint64_t prev_rx_bytes_ = 0;
    uint64_t prev_tx_bytes_ = 0;
    uint64_t prev_net_tick_ = 0;
};
