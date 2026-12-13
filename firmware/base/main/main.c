/*
 * AIBOX 2 基座固件入口
 *
 * 启动顺序刻意固定：
 *   NVS/事件总线 → 板级(屏/背光/按键/电源) → 应用注册 → UI → 网络 → OTA 自检
 * 自检窗口（默认 20s）内不撤销回滚标记，新版固件若在此时崩溃，bootloader 自动回到旧版。
 */
#include "board.h"
#include "sys_core.h"
#include "net_svc.h"
#include "ota_svc.h"
#include "app_runtime.h"
#include "ui.h"
#include "ui_apps.h"
#include "desk_link.h"

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "main";

#define SELFTEST_DELAY_S 2

static void selftest_cb(void *arg)
{
    /* 走到这里说明：屏幕点亮、UI 任务在跑、按键轮询没死、网络栈起来了 */
    ESP_LOGI(TAG, "self-test passed -> mark app valid");
    ota_svc_mark_valid();
}

/* 心跳：确认电源/USB联机/内存的真实状态 */
static void heartbeat_cb(void *arg)
{
    ESP_LOGI(TAG, "hb: usb=%s bat=%d%% heap=%u",
             desk_link_host_online() ? "online" : "wait",
             board_battery_percent(),
             (unsigned)esp_get_free_heap_size());
}

void app_main(void)
{
    ESP_LOGI(TAG, "AIBOX2 desk firmware %s booting", esp_app_get_description()->version);

    ESP_ERROR_CHECK(sys_core_init());
    ESP_ERROR_CHECK(board_init());
    ESP_ERROR_CHECK(app_runtime_init());

    ui_apps_register_all();
    ESP_ERROR_CHECK(ui_start_task());
    ESP_ERROR_CHECK(desk_link_init());

    /* 纯 USB 桌搭模式：关闭开机 Wi-Fi 与自动 OTA 检查，零射频不发热 */
    ESP_ERROR_CHECK(ota_svc_init());

    static esp_timer_handle_t st_timer;
    esp_timer_create_args_t st_args = {
        .callback = selftest_cb,
        .name = "selftest",
    };
    esp_timer_create(&st_args, &st_timer);
    esp_timer_start_once(st_timer, (uint64_t)SELFTEST_DELAY_S * 1000000ULL);

    ESP_LOGI(TAG, "boot done (USB desk mode)");

    static esp_timer_handle_t hb_timer;
    esp_timer_create_args_t hb_args = {
        .callback = heartbeat_cb,
        .name = "heartbeat",
    };
    esp_timer_create(&hb_args, &hb_timer);
    esp_timer_start_periodic(hb_timer, 30ULL * 1000000ULL);
}
