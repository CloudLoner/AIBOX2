#include "sys_core.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_log.h"

static const char *TAG = "sys_core";

#define EVT_QUEUE_LEN   32
#define MAX_SUBS        8

typedef struct {
    sys_event_cb_t cb;
    void *ctx;
} sub_t;

static QueueHandle_t      s_q = NULL;
static SemaphoreHandle_t  s_lock = NULL;
static sub_t              s_subs[16][MAX_SUBS];   /* 按事件 id 索引（1..15） */
static uint8_t            s_sub_cnt[16];

/* ---------------------------------------------------------------- 事件派发 */
static void dispatcher_task(void *arg)
{
    sys_event_t e;
    while (xQueueReceive(s_q, &e, portMAX_DELAY) == pdTRUE) {
        if (e.id >= 16) continue;
        xSemaphoreTake(s_lock, portMAX_DELAY);
        uint8_t n = s_sub_cnt[e.id];
        sub_t snapshot[MAX_SUBS];
        for (uint8_t i = 0; i < n; i++) snapshot[i] = s_subs[e.id][i];
        xSemaphoreGive(s_lock);

        for (uint8_t i = 0; i < n; i++) {
            snapshot[i].cb(&e, snapshot[i].ctx);
        }
    }
}

esp_err_t sys_core_on(sys_event_id_t id, sys_event_cb_t cb, void *ctx)
{
    if (id >= 16 || !cb) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_sub_cnt[id] >= MAX_SUBS) {
        err = ESP_ERR_NO_MEM;
    } else {
        s_subs[id][s_sub_cnt[id]].cb = cb;
        s_subs[id][s_sub_cnt[id]].ctx = ctx;
        s_sub_cnt[id]++;
    }
    xSemaphoreGive(s_lock);
    return err;
}

void sys_core_emit(sys_event_id_t id, int32_t a0, int32_t a1, void *ptr)
{
    if (!s_q) return;
    sys_event_t e = { .id = id, .arg0 = a0, .arg1 = a1, .ptr = ptr };
    if (xQueueSend(s_q, &e, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event %d dropped (queue full)", id);
    }
}

/* ---------------------------------------------------------------- 初始化 */
esp_err_t sys_core_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;

    s_lock = xSemaphoreCreateMutex();
    s_q = xQueueCreate(EVT_QUEUE_LEN, sizeof(sys_event_t));
    if (!s_lock || !s_q) return ESP_ERR_NO_MEM;

    /* 事件派发放在 core0，避免和 LVGL 抢 core1 */
    xTaskCreatePinnedToCore(dispatcher_task, "sys_evt", 4096, NULL, 6, NULL, 0);
    ESP_LOGI(TAG, "core services ready");
    return ESP_OK;
}

/* ---------------------------------------------------------------- 配置中心 */
esp_err_t cfg_get_str(const char *ns, const char *key, char *out, size_t len, const char *def)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READONLY, &h);
    if (err != ESP_OK) {
        if (def) snprintf(out, len, "%s", def);
        return err;
    }
    size_t sz = len;
    err = nvs_get_str(h, key, out, &sz);
    nvs_close(h);
    if (err != ESP_OK && def) snprintf(out, len, "%s", def);
    return err;
}

esp_err_t cfg_set_str(const char *ns, const char *key, const char *val)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, key, val);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t cfg_erase(const char *ns, const char *key)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_erase_key(h, key);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

int32_t cfg_get_i32(const char *ns, const char *key, int32_t def)
{
    nvs_handle_t h;
    int32_t v = def;
    if (nvs_open(ns, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_i32(h, key, &v) != ESP_OK) v = def;
        nvs_close(h);
    }
    return v;
}

esp_err_t cfg_set_i32(const char *ns, const char *key, int32_t val)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(ns, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_i32(h, key, val);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
