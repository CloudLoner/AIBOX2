/*
 * 网络服务：Wi-Fi 连接管理 + 网页配网门户 + SNTP 对时
 *
 * 设计要点：
 *  - 凭证存 NVS(ns=net)，最多记 5 组，按最近成功排序
 *  - 断线指数退避重连（1/2/4/8/16/30s），连续 3 分钟失败自动开配网热点
 *  - 门户带 captive portal 探测页，手机连上热点自动弹窗
 */
#include "net_svc.h"
#include "sys_core.h"
#include "ota_svc.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_sntp.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static const char *TAG = "net_svc";
#define NVS_NS      "net"
#define MAX_AP      5

static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static httpd_handle_t s_httpd = NULL;
static esp_timer_handle_t s_retry_timer = NULL;

static volatile bool s_connected = false;
static char     s_ssid[33] = {0};
static int8_t   s_rssi = -127;
static uint8_t  s_retry_idx = 0;
static int64_t  s_down_since_ms = 0;

static const char kPortalHtml[] =
"<!DOCTYPE html><html><head><meta charset='utf-8'>"
"<meta name='viewport' content='width=device-width,initial-scale=1'>"
"<title>AIBOX2 配网</title><style>"
"body{font-family:-apple-system,Segoe UI,sans-serif;background:#0b1014;color:#c8d6df;"
"margin:0;padding:32px 20px}h1{font-size:20px;color:#26d0ce}"
"input{width:100%;padding:12px;margin:8px 0 16px;border-radius:8px;border:1px solid #22303c;"
"background:#141c24;color:#c8d6df;font-size:16px}"
"button{width:100%;padding:14px;border:0;border-radius:8px;background:#26d0ce;"
"color:#07211f;font-size:16px;font-weight:600}p{color:#8a9bab;font-size:13px}"
"</style></head><body><h1>AIBOX 2 网络设置</h1><!--SCAN-->"
"<form method='POST' action='/save'>"
"<label>Wi-Fi 名称 (SSID)</label><input name='ssid' required>"
"<label>密码</label><input name='pass' type='password'>"
"<label>升级服务器 (manifest.json 地址，可留空)</label>"
"<input name='ota_url' placeholder='http://192.168.1.10:8000/manifest.json'>"
"<button type='submit'>连接</button></form>"
"<p>设备热点名形如 AIBOX2-XXXX。保存后设备会重启联网，热点自动关闭。</p>"
"<p>升级地址留空则沿用 NVS 里已保存的地址；此项用于 OTA 整机升级。</p>"
"</body></html>";

/* ------------------------------------------------------------ 简易 URL 解码 */
static void url_decode(char *s)
{
    char *d = s;
    while (*s) {
        if (*s == '+') { *d++ = ' '; s++; }
        else if (*s == '%' && s[1] && s[2]) {
            char hex[3] = { s[1], s[2], 0 };
            *d++ = (char)strtol(hex, NULL, 16);
            s += 3;
        } else {
            *d++ = *s++;
        }
    }
    *d = 0;
}

/* ------------------------------------------------------------ 凭证读写 */
static uint8_t cred_count(void)
{
    return (uint8_t)cfg_get_i32(NVS_NS, "cnt", 0);
}

static bool cred_load_latest(char *ssid, size_t sl, char *pass, size_t pl)
{
    uint8_t n = cred_count();
    for (int i = (int)n - 1; i >= 0; i--) {
        char k_ssid[8], k_pass[8];
        snprintf(k_ssid, sizeof(k_ssid), "s%d", i);
        snprintf(k_pass, sizeof(k_pass), "p%d", i);
        if (cfg_get_str(NVS_NS, k_ssid, ssid, sl, NULL) == ESP_OK) {
            cfg_get_str(NVS_NS, k_pass, pass, pl, "");
            return true;
        }
    }
    return false;
}

static void cred_store(const char *ssid, const char *pass)
{
    /* 已存在则原地更新，否则追加并淘汰最旧 */
    uint8_t n = cred_count();
    int slot = -1;
    for (int i = 0; i < (int)n; i++) {
        char k[8], tmp[33];
        snprintf(k, sizeof(k), "s%d", i);
        if (cfg_get_str(NVS_NS, k, tmp, sizeof(tmp), NULL) == ESP_OK &&
            strcmp(tmp, ssid) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        if (n >= MAX_AP) {
            /* 简单淘汰：整体前移一格，丢掉最旧 */
            for (int i = 1; i < (int)n; i++) {
                char ks[8], kp[8], ss[33], pp[65];
                snprintf(ks, sizeof(ks), "s%d", i);
                snprintf(kp, sizeof(kp), "p%d", i);
                cfg_get_str(NVS_NS, ks, ss, sizeof(ss), "");
                cfg_get_str(NVS_NS, kp, pp, sizeof(pp), "");
                char dks[8], dkp[8];
                snprintf(dks, sizeof(dks), "s%d", i - 1);
                snprintf(dkp, sizeof(dkp), "p%d", i - 1);
                cfg_set_str(NVS_NS, dks, ss);
                cfg_set_str(NVS_NS, dkp, pp);
            }
            n = MAX_AP - 1;
        }
        slot = n;
        cfg_set_i32(NVS_NS, "cnt", n + 1);
    }
    char k[8];
    snprintf(k, sizeof(k), "s%d", slot);
    cfg_set_str(NVS_NS, k, ssid);
    snprintf(k, sizeof(k), "p%d", slot);
    cfg_set_str(NVS_NS, k, pass ? pass : "");
}

/* ------------------------------------------------------------ 事件处理 */
static void retry_cb(void *arg)
{
    if (s_connected) return;
    ESP_LOGW(TAG, "reconnect attempt %d", s_retry_idx + 1);
    esp_wifi_connect();

    int64_t now = esp_timer_get_time() / 1000;
    if (s_down_since_ms && (now - s_down_since_ms) > 180000 && !s_httpd) {
        ESP_LOGW(TAG, "3 min offline -> provisioning mode");
        net_svc_start_provisioning();
        s_down_since_ms = now;   /* 只触发一次 */
        return;
    }

    /* 指数退避 */
    static const uint8_t delays[] = {1, 2, 4, 8, 16, 30, 30};
    uint8_t d = delays[s_retry_idx < sizeof(delays) ? s_retry_idx : sizeof(delays) - 1];
    if (s_retry_idx < sizeof(delays)) s_retry_idx++;
    esp_timer_stop(s_retry_timer);
    esp_timer_start_once(s_retry_timer, (uint64_t)d * 1000000ULL);
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_STA_START:
            esp_wifi_connect();
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            s_connected = false;
            s_rssi = -127;
            sys_core_emit(SYS_EVT_WIFI_DOWN, 0, 0, NULL);
            int64_t now = esp_timer_get_time() / 1000;
            if (!s_down_since_ms) s_down_since_ms = now;
            if (!s_httpd) retry_cb(NULL);
            break;
        }
        case WIFI_EVENT_AP_STACONNECTED:
            ESP_LOGI(TAG, "client joined provisioning AP");
            break;
        default:
            break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "got ip " IPSTR, IP2STR(&e->ip_info.ip));
        s_connected = true;
        s_retry_idx = 0;
        s_down_since_ms = 0;
        wifi_ap_record_t rec;
        if (esp_wifi_sta_get_ap_info(&rec) == ESP_OK) {
            s_rssi = rec.rssi;
            strncpy(s_ssid, (char *)rec.ssid, sizeof(s_ssid) - 1);
        }
        sys_core_emit(SYS_EVT_WIFI_UP, 0, 0, NULL);
        sys_core_emit(SYS_EVT_IP_GOT, 0, 0, NULL);
        net_svc_start_sntp();
    }
}

static esp_err_t wifi_stack_init(bool sta)
{
    static bool inited = false;
    if (!inited) {
        ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
        ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "event loop");
        inited = true;
    }
    if (sta && !s_sta_netif) {
        s_sta_netif = esp_netif_create_default_wifi_sta();
        esp_event_handler_instance_t h1, h2;
        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                           wifi_event_handler, NULL, &h1);
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                           wifi_event_handler, NULL, &h2);
    }
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&cfg);
    if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;   /* 已初始化 */
    else if (err != ESP_OK) return err;

    if (!s_retry_timer) {
        esp_timer_create_args_t t = {
            .callback = retry_cb,
            .name = "wifi_retry",
        };
        ESP_RETURN_ON_ERROR(esp_timer_create(&t, &s_retry_timer), TAG, "timer");
    }
    return ESP_OK;
}

/* ------------------------------------------------------------ 配网门户 */
static char s_scan_html[1024];   /* 设备扫到的 2.4G 网络，渲染进门户页 */

static esp_err_t h_root(httpd_req_t *req)
{
    const char *tok = strstr(kPortalHtml, "<!--SCAN-->");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    if (!tok) return httpd_resp_send(req, kPortalHtml, HTTPD_RESP_USE_STRLEN);
    if (httpd_resp_send_chunk(req, kPortalHtml, tok - kPortalHtml) != ESP_OK) return ESP_FAIL;
    if (httpd_resp_send_chunk(req, s_scan_html, (ssize_t)strlen(s_scan_html)) != ESP_OK) return ESP_FAIL;
    if (httpd_resp_send_chunk(req, tok + strlen("<!--SCAN-->"), HTTPD_RESP_USE_STRLEN) != ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t h_save(httpd_req_t *req)
{
    char body[512] = {0};
    int len = req->content_len;
    if (len <= 0 || len >= (int)sizeof(body)) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "body too large");
    }
    int r = httpd_req_recv(req, body, len);
    if (r <= 0) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "recv");

    char ssid[64] = {0}, pass[64] = {0}, ota_url[256] = {0};
    char *p = strstr(body, "ssid=");
    if (p) {
        sscanf(p + 5, "%63[^&]", ssid);
        url_decode(ssid);
    }
    p = strstr(body, "pass=");
    if (p) {
        sscanf(p + 5, "%63[^&]", pass);
        url_decode(pass);
    }
    p = strstr(body, "ota_url=");
    if (p) {
        sscanf(p + 8, "%255[^&]", ota_url);
        url_decode(ota_url);
    }
    if (strlen(ssid) == 0) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "ssid required");
    }

    ESP_LOGI(TAG, "provisioning: ssid=%s ota_url=%s", ssid, ota_url);
    cred_store(ssid, pass);
    if (ota_url[0]) ota_svc_set_server(ota_url);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
        "<html><body style='background:#0b1014;color:#c8d6df;font-family:sans-serif;"
        "padding:40px'><h2 style='color:#26d0ce'>已保存</h2><p>设备正在连接 Wi-Fi，"
        "热点即将关闭。</p></body></html>");

    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return ESP_OK;
}

esp_err_t net_svc_start_provisioning(void)
{
    ESP_RETURN_ON_ERROR(wifi_stack_init(true), TAG, "wifi stack");

    if (!s_ap_netif) s_ap_netif = esp_netif_create_default_wifi_ap();

    /* 热点名带 MAC 后缀，避免同型号撞名 */
    uint8_t mac[6] = {0};
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    char ap_ssid[32];
    snprintf(ap_ssid, sizeof(ap_ssid), "AIBOX2-%02X%02X", mac[4], mac[5]);

    wifi_config_t ap_cfg = {0};
    strncpy((char *)ap_cfg.ap.ssid, ap_ssid, sizeof(ap_cfg.ap.ssid));
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_APSTA), TAG, "set mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg), TAG, "ap cfg");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");

    /* 无凭据进配网时，顺手扫一遍周围 2.4G AP，便于远程判断该连哪个 */
    {
        wifi_scan_config_t sc = { .show_hidden = false, .scan_type = WIFI_SCAN_TYPE_ACTIVE };
        if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
            uint16_t n = 20;
            wifi_ap_record_t *res = calloc(20, sizeof(wifi_ap_record_t));
            if (res && esp_wifi_scan_get_ap_records(&n, res) == ESP_OK) {
                ESP_LOGI(TAG, "wifi scan: %u AP(s)", (unsigned)n);
                size_t used = 0;
                s_scan_html[used] = 0;
                used += snprintf(s_scan_html + used, sizeof(s_scan_html) - used,
                                 "<p>附近 2.4G 网络（点名字可直接填入）</p><ul style='padding-left:18px;font-size:13px'>");
                for (int i = 0; i < (int)n; ++i) {
                    ESP_LOGI(TAG, "  [%d] %-24s rssi=%d ch=%d auth=%d", i, res[i].ssid,
                             res[i].rssi, res[i].primary, (int)res[i].authmode);
                    if (!res[i].ssid[0] || used >= sizeof(s_scan_html) - 80) continue;
                    used += snprintf(s_scan_html + used, sizeof(s_scan_html) - used,
                                     "<li><a href='#' onclick=\"document.forms[0].ssid.value='%s';return false\" "
                                     "style='color:#26d0ce'>%s</a> <span style='color:#8a9bab'>%d dBm / ch%d %s</span></li>",
                                     res[i].ssid, res[i].ssid, res[i].rssi, res[i].primary,
                                     res[i].authmode == WIFI_AUTH_OPEN ? "开放" : "加密");
                }
                used += snprintf(s_scan_html + used, sizeof(s_scan_html) - used, "</ul>");
            }
            free(res);
        }
    }

    if (s_httpd) return ESP_OK;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    ESP_RETURN_ON_ERROR(httpd_start(&s_httpd, &cfg), TAG, "httpd");

    httpd_uri_t uri_root = { .uri = "/", .method = HTTP_GET, .handler = h_root };
    httpd_uri_t uri_save = { .uri = "/save", .method = HTTP_POST, .handler = h_save };
    /* 常见 captive portal 探测路径一并回落到配网页 */
    httpd_uri_t uri_gen = { .uri = "/*", .method = HTTP_GET, .handler = h_root };

    httpd_register_uri_handler(s_httpd, &uri_root);
    httpd_register_uri_handler(s_httpd, &uri_save);
    httpd_register_uri_handler(s_httpd, &uri_gen);

    ESP_LOGI(TAG, "provisioning AP: %s  ->  http://192.168.4.1", ap_ssid);
    return ESP_OK;
}

/* ------------------------------------------------------------ 连接 */
esp_err_t net_svc_connect(const char *ssid, const char *pass)
{
    ESP_RETURN_ON_ERROR(wifi_stack_init(true), TAG, "wifi stack");

    wifi_config_t cfg = {0};
    strncpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid) - 1);
    strncpy((char *)cfg.sta.password, pass ? pass : "", sizeof(cfg.sta.password) - 1);
    cfg.sta.threshold.authmode = (pass && strlen(pass)) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "set mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &cfg), TAG, "sta cfg");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    s_retry_idx = 0;
    esp_wifi_connect();
    return ESP_OK;
}

esp_err_t net_svc_init(void)
{
    char ssid[33] = {0}, pass[65] = {0};
    if (cred_load_latest(ssid, sizeof(ssid), pass, sizeof(pass))) {
        ESP_LOGI(TAG, "connecting to saved AP: %s", ssid);
        net_svc_connect(ssid, pass);
        return ESP_OK;
    }
    ESP_LOGW(TAG, "no credentials -> provisioning mode");
    return net_svc_start_provisioning();
}

esp_err_t net_svc_forget_and_reboot(void)
{
    for (int i = 0; i < MAX_AP; i++) {
        char k[8];
        snprintf(k, sizeof(k), "s%d", i);
        cfg_erase(NVS_NS, k);
        snprintf(k, sizeof(k), "p%d", i);
        cfg_erase(NVS_NS, k);
    }
    cfg_set_i32(NVS_NS, "cnt", 0);
    esp_restart();
    return ESP_OK;
}

bool        net_svc_connected(void) { return s_connected; }
const char *net_svc_ssid(void)      { return s_ssid[0] ? s_ssid : "未连接"; }
int8_t      net_svc_rssi(void)      { return s_rssi; }

/* ------------------------------------------------------------ 时间 */
static volatile bool s_time_valid = false;

static void sntp_sync_cb(struct timeval *tv)
{
    s_time_valid = true;
    sys_core_emit(SYS_EVT_TIME_SYNCED, 0, 0, NULL);
    ESP_LOGI(TAG, "system time synced");
}

esp_err_t net_svc_start_sntp(void)
{
    static bool started = false;
    setenv("TZ", "CST-8", 1);
    tzset();
    if (!started) {
        esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "ntp.aliyun.com");
        esp_sntp_setservername(1, "cn.pool.ntp.org");
        esp_sntp_set_time_sync_notification_cb(sntp_sync_cb);
        esp_sntp_init();
        started = true;
    }
    return ESP_OK;
}

bool net_svc_time_valid(void) { return s_time_valid; }

void net_svc_time_str(char *buf, size_t len, const char *fmt)
{
    time_t now = 0;
    struct tm tm_now = {0};
    time(&now);
    localtime_r(&now, &tm_now);
    if (!s_time_valid) {
        snprintf(buf, len, "--:--");
        return;
    }
    strftime(buf, len, fmt, &tm_now);
}
