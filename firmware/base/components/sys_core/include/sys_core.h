#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* 全局事件（框架层唯一的事件通道，UI 不允许被直接跨线程调用） */
typedef enum {
    SYS_EVT_WIFI_UP = 1,
    SYS_EVT_WIFI_DOWN,
    SYS_EVT_IP_GOT,
    SYS_EVT_TIME_SYNCED,
    SYS_EVT_OTA_PROGRESS,     /* arg0 = 0..100 */
    SYS_EVT_OTA_DONE,
    SYS_EVT_OTA_FAILED,       /* arg0 = esp_err_t */
    SYS_EVT_BATTERY_LOW,
    SYS_EVT_KEY,              /* arg0 = key bitmask */
} sys_event_id_t;

typedef struct {
    sys_event_id_t id;
    int32_t  arg0;
    int32_t  arg1;
    void    *ptr;
} sys_event_t;

typedef void (*sys_event_cb_t)(const sys_event_t *evt, void *ctx);

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t sys_core_init(void);

/* 订阅：同一事件最多 8 个订阅者；cb 在 dispatcher 任务上下文执行，禁止阻塞 */
esp_err_t sys_core_on(sys_event_id_t id, sys_event_cb_t cb, void *ctx);
void      sys_core_emit(sys_event_id_t id, int32_t a0, int32_t a1, void *ptr);

/* ---- 配置中心（NVS 之上的一层薄封装，string / i32） ---- */
esp_err_t cfg_get_str(const char *ns, const char *key, char *out, size_t len, const char *def);
esp_err_t cfg_set_str(const char *ns, const char *key, const char *val);
esp_err_t cfg_erase(const char *ns, const char *key);
int32_t   cfg_get_i32(const char *ns, const char *key, int32_t def);
esp_err_t cfg_set_i32(const char *ns, const char *key, int32_t val);

#ifdef __cplusplus
}
#endif
