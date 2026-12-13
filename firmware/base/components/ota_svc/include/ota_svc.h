#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char base_version[32];
    char base_url[256];
    char base_sha256[65];
    char apps_url[256];      /* 应用包索引，可空 */
} ota_manifest_t;

#ifdef __cplusplus
extern "C" {
#endif

/* 读取出厂配置(manifest 地址、当前版本)，并做一次 OTA 分区/回滚状态检查 */
esp_err_t ota_svc_init(void);

/* 异步检查并安装：只在版本号更高时才下 */
esp_err_t ota_svc_check(void);

/* 同步安装指定 manifest（内部也会拉起下载任务） */
esp_err_t ota_svc_install(const ota_manifest_t *m);

/* 当前动作文本，给 UI 用："检查中" / "下载 42%" / "已是最新" */
const char *ota_svc_state_str(void);

/*
 * 自检通过后调用：把当前运行的固件标记为 valid，撤销回滚。
 * 只在“屏幕、网络、按键”都正常之后调用，否则新版固件崩溃会一直回滚不生效。
 */
esp_err_t ota_svc_mark_valid(void);

/* 主动标记失败并重启，回到上一个可用分区 */
esp_err_t ota_svc_rollback_now(void);

/* 设置升级服务器（manifest 地址），设置页用 */
void ota_svc_set_server(const char *url);

#ifdef __cplusplus
}
#endif
