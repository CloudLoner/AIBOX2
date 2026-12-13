#include "sys_metrics.h"
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>

static uint64_t ft_to_u64(const FILETIME& ft) {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

SysSnapshot SysMetrics::sample(bool include_net) {
    SysSnapshot snap{};

    // 1. CPU 占用率（GetSystemTimes，微秒级）
    FILETIME ft_idle{}, ft_kernel{}, ft_user{};
    if (GetSystemTimes(&ft_idle, &ft_kernel, &ft_user)) {
        uint64_t idle = ft_to_u64(ft_idle);
        uint64_t kernel = ft_to_u64(ft_kernel);
        uint64_t user = ft_to_u64(ft_user);
        if (has_prev_cpu_) {
            uint64_t d_idle = idle - prev_idle_;
            uint64_t d_total = (kernel - prev_kernel_) + (user - prev_user_);
            if (d_total > 0) {
                uint64_t busy = (d_total > d_idle) ? (d_total - d_idle) : 0;
                snap.cpu_pct = static_cast<int>((busy * 100ULL + d_total / 2) / d_total);
                if (snap.cpu_pct > 100) snap.cpu_pct = 100;
            }
        }
        prev_idle_ = idle;
        prev_kernel_ = kernel;
        prev_user_ = user;
        has_prev_cpu_ = true;
    }

    // 2. 内存占用率（GlobalMemoryStatusEx，微秒级）
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        snap.mem_pct = static_cast<int>(ms.dwMemoryLoad);
    }

    // 3. 实时网速（仅 Monitor 页需要，Overview 页跳过以进一步降低开销）
    PMIB_IF_TABLE2 table = nullptr;
    if (include_net && GetIfTable2(&table) == NO_ERROR && table) {
        uint64_t rx_sum = 0;
        uint64_t tx_sum = 0;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const MIB_IF_ROW2& row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp) continue;
            if (row.Type == IF_TYPE_SOFTWARE_LOOPBACK || row.Type == IF_TYPE_TUNNEL) continue;
            if (!row.InterfaceAndOperStatusFlags.HardwareInterface) continue;
            rx_sum += row.InOctets;
            tx_sum += row.OutOctets;
        }
        FreeMibTable(table);

        uint64_t now_tick = GetTickCount64();
        if (has_prev_net_ && now_tick > prev_net_tick_) {
            uint64_t dt_ms = now_tick - prev_net_tick_;
            if (rx_sum >= prev_rx_bytes_) {
                snap.rx_kbps = static_cast<uint32_t>(((rx_sum - prev_rx_bytes_) * 1000ULL) / (dt_ms * 1024ULL));
            }
            if (tx_sum >= prev_tx_bytes_) {
                snap.tx_kbps = static_cast<uint32_t>(((tx_sum - prev_tx_bytes_) * 1000ULL) / (dt_ms * 1024ULL));
            }
        }
        prev_rx_bytes_ = rx_sum;
        prev_tx_bytes_ = tx_sum;
        prev_net_tick_ = now_tick;
        has_prev_net_ = true;
    }

    return snap;
}
