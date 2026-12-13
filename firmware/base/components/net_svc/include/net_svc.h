#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 初始化：读 NVS 凭证 → 有则 STA 直连，无则自动开热点配网 */
esp_err_t net_svc_init(void);

bool        net_svc_connected(void);
const char *net_svc_ssid(void);
int8_t      net_svc_rssi(void);

/* 配网：保存凭证并连接（成功则关闭热点） */
esp_err_t net_svc_connect(const char *ssid, const char *pass);
/* 手动进入配网模式（AP + 网页门户） */
esp_err_t net_svc_start_provisioning(void);
/* 清除凭证并重启进入配网 */
esp_err_t net_svc_forget_and_reboot(void);

/* 时间 */
esp_err_t net_svc_start_sntp(void);
bool      net_svc_time_valid(void);
/* 取本地时间，格式 "HH:MM" / "MM-DD" / "HH:MM:SS" */
void      net_svc_time_str(char *buf, size_t len, const char *fmt);

#ifdef __cplusplus
}
#endif
