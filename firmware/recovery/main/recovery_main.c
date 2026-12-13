/*
 * AIBOX 2 恢复固件（factory 分区）
 *
 * 作用：主固件（ota_0 / ota_1）崩了、刷坏了、或者 OTA 中途断电导致启动不了，
 *       IDF bootloader 会自动回落到 factory 这块恢复固件。
 *       它只做三件事：
 *         1. 开热点 AIBOX2-RECOVERY-XXXX（开放，192.168.4.1）
 *         2. 开网页：上传 .bin 直接写进 ota 槽 / 填 URL 在线拉 / 重启
 *         3. 刷完自动切启动分区并重启，回到正常固件
 * 这就是"带 WiFi 的 uboot"的等价实现。
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_https_ota.h"
#include "esp_crt_bundle.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"

static const char *TAG = "rescue";
#define NVS_NS "rescue"

static httpd_handle_t s_httpd;

/* ---------------------------------------------------------------- 工具 */
static const char *state_name(esp_ota_img_states_t s)
{
    switch (s) {
    case ESP_OTA_IMG_NEW:            return "NEW";
    case ESP_OTA_IMG_PENDING_VERIFY: return "PENDING";
    case ESP_OTA_IMG_VALID:          return "VALID";
    case ESP_OTA_IMG_INVALID:        return "INVALID";
    case ESP_OTA_IMG_ABORTED:        return "ABORTED";
    case ESP_OTA_IMG_UNDEFINED:      return "未使用";
    default:                         return "?";
    }
}

static bool slot_has_image(const esp_partition_t *p)
{
    uint8_t magic = 0;
    if (!p) return false;
    if (esp_partition_read(p, 0, &magic, 1) != ESP_OK) return false;
    return magic == 0xE9;   /* 合法 app 镜像首字节 */
}

static bool slot_bootable(const esp_partition_t *p, esp_ota_img_states_t *st_out)
{
    if (!slot_has_image(p)) return false;
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(p, &st);
    if (st_out) *st_out = st;
    return st != ESP_OTA_IMG_ABORTED && st != ESP_OTA_IMG_INVALID;
}

/* 选出要写入的槽：优先“不可启动的那个”，全好就写 ota_1 */
static const esp_partition_t *pick_target_slot(void)
{
    const esp_partition_t *s0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *s1 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    esp_ota_img_states_t st;
    if (s0 && !slot_bootable(s0, &st)) return s0;
    if (s1 && !slot_bootable(s1, &st)) return s1;
    return s1 ? s1 : s0;
}

static void form_get(const char *body, const char *key, char *out, size_t outlen)
{
    out[0] = 0;
    size_t klen = strlen(key);
    const char *p = strstr(body, key);
    if (!p) return;
    p += klen;
    if (*p != '=') return;
    p++;
    size_t n = strcspn(p, "&");
    if (n >= outlen) n = outlen - 1;
    memcpy(out, p, n);
    out[n] = 0;
}

/* ---------------------------------------------------------------- 交接 */
static const esp_partition_t *find_bootable_slot(void)
{
    const esp_partition_t *s0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *s1 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    esp_ota_img_states_t st;
    bool b0 = s0 && slot_bootable(s0, &st);
    esp_ota_img_states_t st0 = st;
    bool b1 = s1 && slot_bootable(s1, &st);
    esp_ota_img_states_t st1 = st;

    /* 优先正在等自检的那个，其次 VALID，最后未使用的 */
    if (b0 && st0 == ESP_OTA_IMG_PENDING_VERIFY) return s0;
    if (b1 && st1 == ESP_OTA_IMG_PENDING_VERIFY) return s1;
    if (b0 && st0 == ESP_OTA_IMG_VALID) return s0;
    if (b1 && st1 == ESP_OTA_IMG_VALID) return s1;
    if (b0) return s0;
    if (b1) return s1;
    return NULL;
}

/* 恢复固件启动时：如果存在可启动的主固件就交回去；连续交接多次仍失败则留在恢复模式 */
static bool try_handoff(void)
{
    nvs_handle_t h;
    int32_t tries = 0;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_get_i32(h, "tries", &tries);
    }
    const esp_partition_t *tgt = find_bootable_slot();
    if (!tgt) {
        ESP_LOGW(TAG, "no bootable app slot, stay in rescue mode");
        if (h) nvs_close(h);
        return false;
    }
    /* VALID 说明能跑起来；UNDEFINED 说明是刚刷进去的新镜像，都应清零计数 */
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(tgt, &st);
    if ((st == ESP_OTA_IMG_VALID || st == ESP_OTA_IMG_UNDEFINED) && tries != 0) {
        tries = 0;
        if (h) { nvs_set_i32(h, "tries", 0); nvs_commit(h); }
    }
    ESP_LOGW(TAG, "handoff target=%s state=%s tries=%d", tgt->label, state_name(st), (int)tries);
    if (tries >= 3) {
        ESP_LOGE(TAG, "app failed to start %d times, stay in rescue mode", (int)tries);
        if (h) nvs_close(h);
        return false;
    }
    tries++;
    if (h) {
        nvs_set_i32(h, "tries", tries);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGW(TAG, "hand off to %s (attempt %d)", tgt->label, (int)tries);
    esp_ota_set_boot_partition(tgt);
    return true;
}

/* ---------------------------------------------------------------- 网页 */
static char s_page[4096];

static void pg(const char *fmt, ...)
{
    size_t n = strlen(s_page);
    if (n >= sizeof(s_page) - 1) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_page + n, sizeof(s_page) - n, fmt, ap);
    va_end(ap);
}

static esp_err_t h_index(httpd_req_t *req)
{
    const esp_partition_t *s0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    const esp_partition_t *s1 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                         ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    esp_ota_img_states_t st0 = ESP_OTA_IMG_UNDEFINED, st1 = st0;
    if (s0) esp_ota_get_state_partition(s0, &st0);
    if (s1) esp_ota_get_state_partition(s1, &st1);

    s_page[0] = 0;
    pg("%s", "<!DOCTYPE html><html><head><meta charset='utf-8'>"
             "<meta name='viewport' content='width=device-width,initial-scale=1'>"
             "<title>AIBOX2 恢复模式</title><style>"
             "body{font-family:-apple-system,Segoe UI,sans-serif;background:#0b1014;color:#c8d6df;"
             "margin:0;padding:28px 18px}h1{font-size:19px;color:#ff7a45}"
             "input,button{width:100%;box-sizing:border-box;padding:12px;margin:6px 0 14px;"
             "border-radius:8px;border:0;font-size:15px}"
             "input{background:#141c24;color:#c8d6df;border:1px solid #22303c}"
             "button{background:#ff7a45;color:#1a0d06;font-weight:600}"
             ".k{background:#141c24;padding:12px;border-radius:8px;font-size:13px;line-height:1.7}"
             "p{color:#8a9bab;font-size:13px}</style></head><body>"
             "<h1>AIBOX 2 · 恢复模式</h1>");
    pg("<div class='k'>ota_0：<b>%s</b>　ota_1：<b>%s</b></div>", state_name(st0), state_name(st1));
    pg("%s", "<p>主固件启动失败，已回落到恢复固件。下面任选一种方式刷回。</p>"
             "<h1 style='font-size:15px;color:#26d0ce'>① 上传固件</h1>"
             "<input type='file' id='f' accept='.bin'>"
             "<button onclick='up()' id='b'>刷写并重启</button><p id='st'></p>"
             "<script>"
             "async function up(){const f=document.getElementById('f').files[0];"
             "if(!f){document.getElementById('st').textContent='请先选择 .bin 文件';return;}"
             "document.getElementById('b').disabled=true;"
             "document.getElementById('st').textContent='正在上传 '+Math.round(f.size/1024)+' KB…';"
             "const r=await fetch('/upload',{method:'POST',body:f});"
             "document.getElementById('st').textContent=r.ok?"
             "'上传完成，设备正在重启（页面会断开）':'刷写失败: '+r.status;}"
             "</script>"
             "<h1 style='font-size:15px;color:#26d0ce'>② 在线拉取</h1>"
             "<form method='POST' action='/url'>"
             "<input name='url' placeholder='https://…/aibox2_base.bin' required>"
             "<input name='ssid' placeholder='Wi-Fi SSID（可选，路由器 2.4G）'>"
             "<input name='pass' placeholder='Wi-Fi 密码（可选）'>"
             "<button type='submit'>下载并刷写</button></form>"
             "<form method='POST' action='/reboot'>"
             "<button style='background:#26d0ce'>重启设备</button></form>");
    pg("<p>恢复固件 %s ｜ 热点 AIBOX2-RECOVERY-XXXX</p></body></html>",
       esp_app_get_description()->version);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, s_page, HTTPD_RESP_USE_STRLEN);
}

static void reboot_soon(void)
{
    vTaskDelay(pdMS_TO_TICKS(1200));
    esp_restart();
}

static esp_err_t h_upload(httpd_req_t *req)
{
    const esp_partition_t *target = pick_target_slot();
    if (!target) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no slot");

    ESP_LOGW(TAG, "upload -> %s, content_len=%d", target->label, req->content_len);
    esp_ota_handle_t ota = 0;
    if (esp_ota_begin(target, OTA_SIZE_UNKNOWN, &ota) != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "ota_begin failed");
    }

    char buf[4096];
    int left = req->content_len;
    bool ok = true;
    while (left > 0) {
        int ask = left < (int)sizeof(buf) ? left : (int)sizeof(buf);
        int r = httpd_req_recv(req, buf, ask);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) { ok = false; break; }
        if (esp_ota_write(ota, buf, r) != ESP_OK) { ok = false; break; }
        left -= r;
    }

    if (!ok || esp_ota_end(ota) != ESP_OK) {
        ESP_LOGE(TAG, "upload failed");
        esp_ota_abort(ota);
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "write failed");
    }

    esp_ota_set_boot_partition(target);
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, "tries", 0);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGW(TAG, "upload ok -> boot %s", target->label);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req, "<html><body style='background:#0b1014;color:#c8d6df;"
                            "font-family:sans-serif;padding:36px'><h2 style='color:#26d0ce'>"
                            "刷写成功</h2><p>设备即将重启进入新固件。</p></body></html>");
    xTaskCreate((TaskFunction_t)reboot_soon, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

/* 在线拉取：交给后台任务做，避免阻塞 HTTP */
typedef struct {
    char url[256];
    char ssid[40];
    char pass[64];
} dl_job_t;
static dl_job_t s_job;
static bool s_downloading;

static void dl_task(void *arg)
{
    dl_job_t *j = (dl_job_t *)arg;
    esp_http_client_config_t http = {
        .url = j->url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 20000,
        .keep_alive_enable = true,
    };
    esp_https_ota_config_t cfg = { .http_config = &http };
    esp_https_ota_handle_t h = NULL;
    esp_err_t err = esp_https_ota_begin(&cfg, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ota begin failed 0x%x", err);
        s_downloading = false;
        vTaskDelete(NULL);
    }
    ESP_LOGW(TAG, "downloading %s (%d bytes)", j->url, (int)esp_https_ota_get_image_size(h));

    while ((err = esp_https_ota_perform(h)) == ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
        static int last;
        int p = (int)(esp_https_ota_get_image_len_read(h) * 100 /
                      (esp_https_ota_get_image_size(h) ? esp_https_ota_get_image_size(h) : 1));
        if (p / 10 != last / 10) { ESP_LOGI(TAG, "progress %d%%", p); last = p; }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "perform failed 0x%x", err);
        esp_https_ota_abort(h);
        s_downloading = false;
        vTaskDelete(NULL);
    }
    err = esp_https_ota_finish(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "finish failed 0x%x", err);
        s_downloading = false;
        vTaskDelete(NULL);
    }

    nvs_handle_t nh;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nh) == ESP_OK) {
        nvs_set_i32(nh, "tries", 0);
        nvs_commit(nh);
        nvs_close(nh);
    }
    ESP_LOGW(TAG, "remote ota ok, restarting");
    esp_restart();
}

static esp_err_t h_url(httpd_req_t *req)
{
    char body[512] = {0};
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body too large");
    }
    if (httpd_req_recv(req, body, len) <= 0) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "recv");
    }
    if (s_downloading) {
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, "正在下载中");
    }
    form_get(body, "url", s_job.url, sizeof(s_job.url));
    form_get(body, "ssid", s_job.ssid, sizeof(s_job.ssid));
    form_get(body, "pass", s_job.pass, sizeof(s_job.pass));
    if (!s_job.url[0]) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "url required");
    }

    /* 如果给了 Wi-Fi，先切到 APSTA 并连上 */
    if (s_job.ssid[0]) {
        wifi_config_t sta = {0};
        strncpy((char *)sta.sta.ssid, s_job.ssid, sizeof(sta.sta.ssid) - 1);
        strncpy((char *)sta.sta.password, s_job.pass, sizeof(sta.sta.password) - 1);
        sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
        esp_wifi_set_mode(WIFI_MODE_APSTA);
        esp_wifi_set_config(WIFI_IF_STA, &sta);
        esp_wifi_connect();
        vTaskDelay(pdMS_TO_TICKS(4000));
    }

    s_downloading = true;
    xTaskCreate(dl_task, "dl", 8192, &s_job, 5, NULL);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req, "<html><body style='background:#0b1014;color:#c8d6df;"
                            "font-family:sans-serif;padding:36px'><h2 style='color:#26d0ce'>"
                            "已开始下载</h2><p>下载完成后自动刷写并重启，可回来看这一页。</p>"
                            "</body></html>");
    return ESP_OK;
}

static esp_err_t h_reboot(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_sendstr(req, "rebooting");
    xTaskCreate((TaskFunction_t)reboot_soon, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

/* ---------------------------------------------------------------- WiFi */
static void wifi_ap_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t ic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ic));

    uint8_t mac[6] = {0};
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    char ssid[32];
    snprintf(ssid, sizeof(ssid), "AIBOX2-RECOVERY-%02X%02X", mac[4], mac[5]);

    wifi_config_t ap = {0};
    strncpy((char *)ap.ap.ssid, ssid, sizeof(ap.ap.ssid) - 1);
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGW(TAG, "rescue AP: %s -> http://192.168.4.1", ssid);
}

/* ---------------------------------------------------------------- main */
void app_main(void)
{
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    ESP_LOGW(TAG, "==== AIBOX 2 rescue firmware %s ====",
             esp_app_get_description()->version);

    /* 有可用主固件就交回去 */
    if (try_handoff()) {
        esp_restart();
        return;
    }

    wifi_ap_start();

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 8;
    cfg.stack_size = 8192;
    ESP_ERROR_CHECK(httpd_start(&s_httpd, &cfg));

    httpd_uri_t u_index  = { .uri = "/",       .method = HTTP_GET,  .handler = h_index };
    httpd_uri_t u_upload = { .uri = "/upload", .method = HTTP_POST, .handler = h_upload };
    httpd_uri_t u_url    = { .uri = "/url",    .method = HTTP_POST, .handler = h_url };
    httpd_uri_t u_reboot = { .uri = "/reboot", .method = HTTP_POST, .handler = h_reboot };
    httpd_register_uri_handler(s_httpd, &u_index);
    httpd_register_uri_handler(s_httpd, &u_upload);
    httpd_register_uri_handler(s_httpd, &u_url);
    httpd_register_uri_handler(s_httpd, &u_reboot);

    ESP_LOGW(TAG, "web ready: http://192.168.4.1");

    /* 心跳：USB CDC 重新枚举要 20 秒左右，靠它确认恢复固件还活着 */
    while (1) {
        const esp_partition_t *s0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                             ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
        const esp_partition_t *s1 = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                             ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
        esp_ota_img_states_t st0 = ESP_OTA_IMG_UNDEFINED, st1 = st0;
        if (s0) esp_ota_get_state_partition(s0, &st0);
        if (s1) esp_ota_get_state_partition(s1, &st1);
        ESP_LOGW(TAG, "rescue alive: ota_0=%s ota_1=%s heap=%u",
                 state_name(st0), state_name(st1), (unsigned)esp_get_free_heap_size());
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}
