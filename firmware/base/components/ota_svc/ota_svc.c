/*
 * OTA 引擎：整机 A/B 升级（Tier A） + 回滚保护
 *
 * 流程：
 *   1. GET <manifest_url> 拿 JSON  { "base": {version, url, sha256}, "apps": {...} }
 *   2. 版本号比较（semver 数字段），显著更高才升级
 *   3. esp_https_ota 流式写入 ota_1，带进度事件
 *   4. 重启；新版启动后必须调用 ota_svc_mark_valid()，否则 bootloader 自动回滚
 */
#include "ota_svc.h"
#include "sys_core.h"

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "mbedtls/sha256.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "cJSON.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>

static const char *TAG = "ota_svc";

#define NVS_NS "ota"
#define KEY_URL "manifest_url"

static char s_state[48] = "空闲";
static volatile bool s_busy = false;
static ota_manifest_t s_manifest;

/* -------------------------------------------------------------- 工具 */
static int version_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        int na = 0, nb = 0;
        while (*a >= '0' && *a <= '9') na = na * 10 + (*a++ - '0');
        while (*b >= '0' && *b <= '9') nb = nb * 10 + (*b++ - '0');
        if (na != nb) return na > nb ? 1 : -1;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    if (*a == 0 && *b == 0) return 0;
    return *a ? 1 : -1;
}

static void set_state(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_state, sizeof(s_state), fmt, ap);
    va_end(ap);
    ESP_LOGI(TAG, "%s", s_state);
}

/* -------------------------------------------------------------- manifest */
/* 用 perform 驱动：它内部会跟随 3xx（doubaocdn 短链会跳转），数据从事件里收 */
typedef struct {
    char *buf;
    size_t cap;
    size_t len;
} body_ctx_t;

static esp_err_t body_evt(esp_http_client_event_t *e)
{
    body_ctx_t *c = (body_ctx_t *)e->user_data;
    if (e->event_id == HTTP_EVENT_ON_DATA && c && e->data && e->data_len > 0
        && esp_http_client_get_status_code(e->client) == 200) {
        size_t room = c->cap - 1 - c->len;
        size_t n = (size_t)e->data_len < room ? (size_t)e->data_len : room;
        if (n > 0) {
            memcpy(c->buf + c->len, e->data, n);
            c->len += n;
            c->buf[c->len] = 0;
        }
    }
    return ESP_OK;
}

static esp_err_t fetch_manifest(const char *url, ota_manifest_t *out)
{
    char *buf = calloc(1, 4096);
    if (!buf) return ESP_ERR_NO_MEM;

    body_ctx_t ctx = { .buf = buf, .cap = 4096, .len = 0 };
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
        .max_redirection_count = 5,
        .event_handler = body_evt,
        .user_data = &ctx,
    };

    esp_http_client_handle_t cli = esp_http_client_init(&cfg);
    if (!cli) { free(buf); return ESP_ERR_NO_MEM; }

    esp_err_t ret = esp_http_client_perform(cli);
    int status = esp_http_client_get_status_code(cli);
    esp_http_client_cleanup(cli);

    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "manifest request failed: %s", esp_err_to_name(ret));
        free(buf);
        return ret;
    }
    if (status != 200) {
        ESP_LOGW(TAG, "manifest HTTP %d", status);
        free(buf);
        return ESP_FAIL;
    }

    cJSON *root = cJSON_Parse(buf);
    ESP_LOGI(TAG, "manifest body %u bytes: %.120s", (unsigned)ctx.len, buf);
    free(buf);
    if (!root) { ESP_LOGE(TAG, "manifest not valid json"); return ESP_ERR_INVALID_ARG; }

    memset(out, 0, sizeof(*out));
    cJSON *base = cJSON_GetObjectItem(root, "base");
    if (base) {
        cJSON *v = cJSON_GetObjectItem(base, "version");
        cJSON *u = cJSON_GetObjectItem(base, "url");
        cJSON *s = cJSON_GetObjectItem(base, "sha256");
        if (cJSON_IsString(v)) snprintf(out->base_version, sizeof(out->base_version), "%s", v->valuestring);
        if (cJSON_IsString(u)) snprintf(out->base_url, sizeof(out->base_url), "%s", u->valuestring);
        if (cJSON_IsString(s)) snprintf(out->base_sha256, sizeof(out->base_sha256), "%s", s->valuestring);
    }
    cJSON *apps = cJSON_GetObjectItem(root, "apps");
    if (apps) {
        cJSON *u = cJSON_GetObjectItem(apps, "index_url");
        if (cJSON_IsString(u)) snprintf(out->apps_url, sizeof(out->apps_url), "%s", u->valuestring);
    }
    cJSON_Delete(root);

    if (!out->base_version[0] || !out->base_url[0]) {
        ESP_LOGE(TAG, "manifest missing base.version/base.url");
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}

/* -------------------------------------------------------------- 校验 */
/* 下载完成后、切换分区前，按清单里的 sha256 复核已写入的镜像。
   清单若没给 sha256 则跳过（兼容旧清单），但要打警告。 */
static bool verify_image_sha256(const esp_partition_t *part, size_t img_size,
                                const char *expect_hex)
{
    if (!expect_hex || !expect_hex[0]) {
        ESP_LOGW(TAG, "manifest has no sha256, skip digest check");
        return true;
    }
    if (!part || img_size == 0) return false;

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);

    const size_t chunk = 4096;
    uint8_t *buf = malloc(chunk);
    if (!buf) { mbedtls_sha256_free(&ctx); return false; }

    bool ok = true;
    for (size_t off = 0; off < img_size; off += chunk) {
        size_t n = (img_size - off) < chunk ? (img_size - off) : chunk;
        if (esp_partition_read(part, off, buf, n) != ESP_OK) { ok = false; break; }
        mbedtls_sha256_update(&ctx, buf, n);
    }
    free(buf);

    uint8_t digest[32];
    char hex[65];
    if (ok) {
        mbedtls_sha256_finish(&ctx, digest);
        for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
        ok = (strcasecmp(hex, expect_hex) == 0);
        if (!ok) ESP_LOGE(TAG, "sha256 mismatch: got %.16s.. want %.16s..", hex, expect_hex);
    } else {
        ESP_LOGE(TAG, "read back failed during digest check");
    }
    mbedtls_sha256_free(&ctx);
    return ok;
}

/* -------------------------------------------------------------- 安装 */
typedef struct {
    ota_manifest_t m;
} install_arg_t;

static void ota_task(void *arg)
{
    install_arg_t *ia = (install_arg_t *)arg;
    esp_err_t err = ESP_FAIL;

    set_state("连接固件服务器");
    esp_http_client_config_t http = {
        .url = ia->m.base_url,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = true,
        .max_redirection_count = 5,
    };
    esp_https_ota_config_t ota_cfg = {
        .http_config = &http,
    };

    esp_https_ota_handle_t h = NULL;
    err = esp_https_ota_begin(&ota_cfg, &h);
    if (err != ESP_OK) {
        set_state("连接失败(0x%x)", err);
        goto finish;
    }

    int total = esp_https_ota_get_image_size(h);
    int last_pct = -1;
    while (1) {
        err = esp_https_ota_perform(h);
        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) break;

        int read = esp_https_ota_get_image_len_read(h);
        if (total > 0) {
            int pct = (int)((int64_t)read * 100 / total);
            if (pct != last_pct) {
                last_pct = pct;
                set_state("下载 %d%%", pct);
                sys_core_emit(SYS_EVT_OTA_PROGRESS, pct, 0, NULL);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    if (err != ESP_OK || !esp_https_ota_is_complete_data_received(h)) {
        set_state("下载失败(0x%x)", err);
        esp_https_ota_abort(h);
        goto finish;
    }

    {
        const esp_partition_t *upd = esp_ota_get_next_update_partition(NULL);
        size_t img_size = (size_t)esp_https_ota_get_image_size(h);
        set_state("校验镜像 %s", ia->m.base_sha256[0] ? "sha256" : "(无摘要)");
        if (!verify_image_sha256(upd, img_size, ia->m.base_sha256)) {
            set_state("镜像校验失败，已丢弃");
            esp_https_ota_abort(h);
            err = ESP_ERR_INVALID_CRC;
            goto finish;
        }
    }

    err = esp_https_ota_finish(h);
    if (err == ESP_OK) {
        set_state("升级完成，重启中");
        sys_core_emit(SYS_EVT_OTA_DONE, 0, 0, NULL);
        vTaskDelay(pdMS_TO_TICKS(800));
        esp_restart();
    } else {
        set_state("写入失败(0x%x)", err);
    }

finish:
    if (err != ESP_OK) sys_core_emit(SYS_EVT_OTA_FAILED, (int32_t)err, 0, NULL);
    s_busy = false;
    free(ia);
    vTaskDelete(NULL);
}

esp_err_t ota_svc_install(const ota_manifest_t *m)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;
    if (!m || !m->base_url[0]) return ESP_ERR_INVALID_ARG;

    install_arg_t *ia = calloc(1, sizeof(*ia));
    if (!ia) return ESP_ERR_NO_MEM;
    ia->m = *m;

    s_busy = true;
    if (xTaskCreatePinnedToCore(ota_task, "ota", 8192, ia, 5, NULL, 0) != pdPASS) {
        free(ia);
        s_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

/* -------------------------------------------------------------- 检查 */
static void check_task(void *arg)
{
    char url[256] = {0};
    cfg_get_str(NVS_NS, KEY_URL, url, sizeof(url), "");
    if (!url[0]) {
        set_state("未配置升级服务器");
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    set_state("检查更新");
    ota_manifest_t m;
    esp_err_t err = fetch_manifest(url, &m);
    if (err != ESP_OK) {
        set_state("检查失败(0x%x)", err);
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    const char *cur = esp_app_get_description()->version;
    ESP_LOGI(TAG, "current %s / remote %s", cur, m.base_version);
    if (version_cmp(m.base_version, cur) <= 0) {
        set_state("已是最新 (%s)", cur);
        s_busy = false;
        vTaskDelete(NULL);
        return;
    }

    s_manifest = m;
    s_busy = false;     /* install 会自己置回 busy */
    if (ota_svc_install(&m) != ESP_OK) {
        set_state("启动升级失败");
    }
    vTaskDelete(NULL);
}

esp_err_t ota_svc_check(void)
{
    if (s_busy) return ESP_ERR_INVALID_STATE;
    s_busy = true;
    if (xTaskCreatePinnedToCore(check_task, "ota_chk", 6144, NULL, 5, NULL, 0) != pdPASS) {
        s_busy = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

const char *ota_svc_state_str(void) { return s_state; }

/* -------------------------------------------------------------- 回滚 */
esp_err_t ota_svc_mark_valid(void)
{
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "app marked valid, rollback cancelled");
    } else {
        ESP_LOGW(TAG, "mark valid failed 0x%x", err);
    }
    return err;
}

esp_err_t ota_svc_rollback_now(void)
{
    ESP_LOGW(TAG, "manual rollback requested");
    return esp_ota_mark_app_invalid_rollback_and_reboot();
}

esp_err_t ota_svc_init(void)
{
    /* 分区状态：新固件首次启动处于 PENDING_VERIFY，靠 mark_valid 转正 */
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(running, &st) == ESP_OK) {
        if (st == ESP_OTA_IMG_PENDING_VERIFY) {
            ESP_LOGW(TAG, "running new image, waiting for self-test to mark valid");
        }
    }
    ESP_LOGI(TAG, "running from %s, version %s",
             running->label, esp_app_get_description()->version);
    return ESP_OK;
}

/* 配置入口给 UI 的设置页用 */
void ota_svc_set_server(const char *url)
{
    cfg_set_str(NVS_NS, KEY_URL, url ? url : "");
}
