#include "desk_link.h"
#include "board.h"
#include "sys_core.h"

#include "cJSON.h"
#include "mbedtls/base64.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG = "desk_link";
static const char *FRAME_PREFIX = "@AIBOX:";
#define FRAME_PREFIX_LEN 7
#define RX_LINE_MAX      1024

static SemaphoreHandle_t s_tx_mtx = NULL;
static SemaphoreHandle_t s_state_mtx = NULL;
static const uint16_t *s_fb_ptr = NULL;
static int s_fb_w = 0;
static int s_fb_h = 0;
static volatile int s_rot_req = -1;
static volatile int s_theme_req = -1;
static volatile int s_screen_req = -1;
static char s_open_req[24] = {0};
static bool s_health_pending = false;
static desk_health_alert_t s_health_alert = {0};
static bool s_ai_pending = false;
static desk_ai_event_t s_ai_event = {0};
static desk_vocab_t s_vocab = {0};
static uint32_t s_vocab_seq = 0;
static int s_apf_max_slots = 0;
static desk_apf_begin_fn_t s_apf_begin = NULL;
static desk_apf_chunk_fn_t s_apf_chunk = NULL;
static desk_apf_end_fn_t   s_apf_end = NULL;
static desk_apf_reset_fn_t s_apf_reset = NULL;
static desk_state_t s_state = {
    .host_online = false,
    .sys_valid = false,
    .weather_valid = false,
    .cond = "--",
    .city = "--",
    .off_work_hour = 18,
    .off_work_min = 30,
};

void desk_link_send_json(const char *json_payload)
{
    if (!json_payload || !s_tx_mtx) return;

    char buf[384];
    int n = snprintf(buf, sizeof(buf), "\n%s%s\n", FRAME_PREFIX, json_payload);
    if (n <= 0 || n >= (int)sizeof(buf)) return;

    if (xSemaphoreTake(s_tx_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
        usb_serial_jtag_write_bytes(buf, (size_t)n, pdMS_TO_TICKS(50));
        xSemaphoreGive(s_tx_mtx);
    }
}

void desk_link_send_view(const char *view_id)
{
    if (!view_id) return;
    char payload[96];
    snprintf(payload, sizeof(payload), "{\"t\":\"view\",\"id\":\"%s\"}", view_id);
    desk_link_send_json(payload);
}

void desk_link_send_key(uint8_t key_mask)
{
    if (key_mask & KEY_LEFT) {
        desk_link_send_json("{\"t\":\"key\",\"k\":\"L\",\"act\":\"short\"}");
    }
    if (key_mask & KEY_MIDDLE) {
        desk_link_send_json("{\"t\":\"key\",\"k\":\"M\",\"act\":\"short\"}");
    }
    if (key_mask & KEY_RIGHT) {
        desk_link_send_json("{\"t\":\"key\",\"k\":\"R\",\"act\":\"short\"}");
    }
    if (key_mask & KEY_BACK) {
        desk_link_send_json("{\"t\":\"key\",\"k\":\"Q\",\"act\":\"short\"}");
    }
}

void desk_link_get_state(desk_state_t *out)
{
    if (!out) return;
    if (s_state_mtx && xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        *out = s_state;
        xSemaphoreGive(s_state_mtx);
    } else {
        memset(out, 0, sizeof(*out));
    }
}

bool desk_link_host_online(void)
{
    bool online = false;
    if (s_state_mtx && xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        online = s_state.host_online;
        xSemaphoreGive(s_state_mtx);
    }
    return online;
}

void desk_link_register_fb(const uint16_t *fb_rgb565, int width, int height)
{
    s_fb_ptr = fb_rgb565;
    s_fb_w = width;
    s_fb_h = height;
}

int desk_link_take_rot_req(void)
{
    int r = s_rot_req;
    if (r >= 0) s_rot_req = -1;
    return r;
}

int desk_link_take_theme_req(void)
{
    int t = s_theme_req;
    if (t >= 0) s_theme_req = -1;
    return t;
}

int desk_link_take_screen_req(void)
{
    int s = s_screen_req;
    if (s >= 0) s_screen_req = -1;
    return s;
}

bool desk_link_take_health_alert(desk_health_alert_t *out)
{
    if (!out || !s_state_mtx) return false;
    bool got = false;
    if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_health_pending) {
            *out = s_health_alert;
            s_health_pending = false;
            got = true;
        }
        xSemaphoreGive(s_state_mtx);
    }
    return got;
}

void desk_link_send_health_ack(const char *kind)
{
    char payload[64];
    snprintf(payload, sizeof(payload), "{\"t\":\"health_ack\",\"kind\":\"%s\"}",
             (kind && kind[0]) ? kind : "sit");
    desk_link_send_json(payload);
}

void desk_link_register_apf_ops(int max_slots,
                                desk_apf_begin_fn_t on_begin,
                                desk_apf_chunk_fn_t on_chunk,
                                desk_apf_end_fn_t on_end,
                                desk_apf_reset_fn_t on_reset)
{
    s_apf_max_slots = max_slots;
    s_apf_begin = on_begin;
    s_apf_chunk = on_chunk;
    s_apf_end = on_end;
    s_apf_reset = on_reset;
}

bool desk_link_take_ai_event(desk_ai_event_t *out)
{
    if (!out || !s_state_mtx) return false;
    bool got = false;
    if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_ai_pending) {
            *out = s_ai_event;
            s_ai_pending = false;
            got = true;
        }
        xSemaphoreGive(s_state_mtx);
    }
    return got;
}

bool desk_link_take_open_req(char *out_id, size_t len)
{
    if (!out_id || len == 0 || !s_state_mtx) return false;
    bool got = false;
    if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_open_req[0] != '\0') {
            strncpy(out_id, s_open_req, len - 1);
            out_id[len - 1] = '\0';
            s_open_req[0] = '\0';
            got = true;
        }
        xSemaphoreGive(s_state_mtx);
    }
    return got;
}

static void write_raw_line(const char *data, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t chunk = (len - off > 256) ? 256 : (len - off);
        int w = usb_serial_jtag_write_bytes(data + off, chunk, pdMS_TO_TICKS(200));
        if (w <= 0) {
            vTaskDelay(pdMS_TO_TICKS(2));
            continue;
        }
        off += (size_t)w;
    }
}

static void dump_screenshot(void)
{
    if (!s_fb_ptr || s_fb_w <= 0 || s_fb_h <= 0 || !s_tx_mtx) {
        desk_link_send_json("{\"t\":\"shot_err\",\"msg\":\"no_fb\"}");
        return;
    }

    if (xSemaphoreTake(s_tx_mtx, pdMS_TO_TICKS(500)) != pdTRUE) return;

    char hdr[64];
    int hn = snprintf(hdr, sizeof(hdr), "\n@AIBOX_SHOT_BEGIN %d %d\n", s_fb_w, s_fb_h);
    if (hn > 0) write_raw_line(hdr, (size_t)hn);

    size_t row_bytes = (size_t)s_fb_w * sizeof(uint16_t);
    /* 320*2 = 640B -> Base64 = 856B */
    static char line_buf[1024];
    for (int y = 0; y < s_fb_h; ++y) {
        int prefix_len = snprintf(line_buf, sizeof(line_buf), "@AIBOX_SHOT_ROW %d ", y);
        size_t b64_len = 0;
        const unsigned char *row_ptr = (const unsigned char *)(s_fb_ptr + (size_t)y * (size_t)s_fb_w);
        if (mbedtls_base64_encode((unsigned char *)(line_buf + prefix_len),
                                  sizeof(line_buf) - (size_t)prefix_len - 2,
                                  &b64_len, row_ptr, row_bytes) == 0) {
            size_t total = (size_t)prefix_len + b64_len;
            line_buf[total++] = '\n';
            write_raw_line(line_buf, total);
        }
        if ((y & 3) == 3) {
            vTaskDelay(pdMS_TO_TICKS(2)); /* 流控防上位机串口缓冲丢行 */
        }
    }

    const char *end_str = "@AIBOX_SHOT_END\n";
    write_raw_line(end_str, strlen(end_str));
    xSemaphoreGive(s_tx_mtx);
}

static void handle_time_frame(const cJSON *root)
{
    const cJSON *ts = cJSON_GetObjectItemCaseSensitive(root, "ts");
    const cJSON *tz = cJSON_GetObjectItemCaseSensitive(root, "tz");
    const cJSON *ow = cJSON_GetObjectItemCaseSensitive(root, "off_work");

    if (cJSON_IsNumber(ts)) {
        struct timeval tv = {
            .tv_sec = (time_t)ts->valuedouble,
            .tv_usec = 0,
        };
        settimeofday(&tv, NULL);
    }

    if (cJSON_IsNumber(tz)) {
        /* POSIX TZ 符号与偏移相反：东八区(+28800s) 写作 UTC-8 */
        long tz_sec = (long)tz->valuedouble;
        long total_min = -tz_sec / 60;
        char sign = total_min >= 0 ? '+' : '-';
        long abs_min = total_min >= 0 ? total_min : -total_min;
        char tz_str[32];
        snprintf(tz_str, sizeof(tz_str), "UTC%c%ld:%02ld", sign, abs_min / 60, abs_min % 60);
        setenv("TZ", tz_str, 1);
        tzset();
    }

    if (cJSON_IsString(ow) && ow->valuestring) {
        int h = 18, m = 30;
        if (sscanf(ow->valuestring, "%d:%d", &h, &m) == 2 && h >= 0 && h <= 23 && m >= 0 && m <= 59) {
            if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                s_state.off_work_hour = h;
                s_state.off_work_min = m;
                xSemaphoreGive(s_state_mtx);
            }
        }
    }

    sys_core_emit(SYS_EVT_TIME_SYNCED, 0, 0, NULL);
}

static void handle_sys_frame(const cJSON *root)
{
    const cJSON *cpu = cJSON_GetObjectItemCaseSensitive(root, "cpu");
    const cJSON *mem = cJSON_GetObjectItemCaseSensitive(root, "mem");
    const cJSON *rx  = cJSON_GetObjectItemCaseSensitive(root, "rx");
    const cJSON *tx  = cJSON_GetObjectItemCaseSensitive(root, "tx");
    const cJSON *act = cJSON_GetObjectItemCaseSensitive(root, "act");

    if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (cJSON_IsNumber(cpu)) s_state.cpu_pct = cpu->valueint;
        if (cJSON_IsNumber(mem)) s_state.mem_pct = mem->valueint;
        if (cJSON_IsNumber(rx))  s_state.rx_kbps = (uint32_t)(rx->valuedouble >= 0 ? rx->valuedouble : 0);
        if (cJSON_IsNumber(tx))  s_state.tx_kbps = (uint32_t)(tx->valuedouble >= 0 ? tx->valuedouble : 0);
        if (cJSON_IsNumber(act)) s_state.pc_active = (act->valueint != 0);
        s_state.sys_valid = true;
        xSemaphoreGive(s_state_mtx);
    }
}

static void handle_weather_frame(const cJSON *root)
{
    const cJSON *temp  = cJSON_GetObjectItemCaseSensitive(root, "temp");
    const cJSON *feels = cJSON_GetObjectItemCaseSensitive(root, "feels");
    const cJSON *humid = cJSON_GetObjectItemCaseSensitive(root, "humid");
    const cJSON *wind  = cJSON_GetObjectItemCaseSensitive(root, "wind");
    const cJSON *hi    = cJSON_GetObjectItemCaseSensitive(root, "hi");
    const cJSON *lo    = cJSON_GetObjectItemCaseSensitive(root, "lo");
    const cJSON *cond  = cJSON_GetObjectItemCaseSensitive(root, "cond");
    const cJSON *city  = cJSON_GetObjectItemCaseSensitive(root, "city");

    if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (cJSON_IsNumber(temp))  s_state.temp_c    = temp->valueint;
        if (cJSON_IsNumber(feels)) s_state.feels_c   = feels->valueint;
        else                       s_state.feels_c   = s_state.temp_c;
        if (cJSON_IsNumber(humid)) s_state.humid_pct = humid->valueint;
        if (cJSON_IsNumber(wind))  s_state.wind_kmh  = wind->valueint;
        if (cJSON_IsNumber(hi))    s_state.high_c    = hi->valueint;
        else                       s_state.high_c    = s_state.temp_c;
        if (cJSON_IsNumber(lo))    s_state.low_c     = lo->valueint;
        else                       s_state.low_c     = s_state.temp_c;
        if (cJSON_IsString(cond) && cond->valuestring) {
            strncpy(s_state.cond, cond->valuestring, sizeof(s_state.cond) - 1);
            s_state.cond[sizeof(s_state.cond) - 1] = '\0';
        }
        if (cJSON_IsString(city) && city->valuestring) {
            strncpy(s_state.city, city->valuestring, sizeof(s_state.city) - 1);
            s_state.city[sizeof(s_state.city) - 1] = '\0';
        }
        s_state.weather_valid = true;
        xSemaphoreGive(s_state_mtx);
    }
}

static void handle_frame(const char *json_str)
{
    cJSON *root = cJSON_Parse(json_str);
    if (!root) return;

    const cJSON *type = cJSON_GetObjectItemCaseSensitive(root, "t");
    if (cJSON_IsString(type) && type->valuestring) {
        if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
            s_state.host_online = true;
            xSemaphoreGive(s_state_mtx);
        }

        if (strcmp(type->valuestring, "ping") == 0) {
            char pong[96];
            snprintf(pong, sizeof(pong), "{\"t\":\"pong\",\"ver\":\"%s\"}",
                     esp_app_get_description()->version);
            desk_link_send_json(pong);
        } else if (strcmp(type->valuestring, "time") == 0) {
            handle_time_frame(root);
        } else if (strcmp(type->valuestring, "sys") == 0) {
            handle_sys_frame(root);
        } else if (strcmp(type->valuestring, "weather") == 0) {
            handle_weather_frame(root);
        } else if (strcmp(type->valuestring, "shot") == 0) {
            dump_screenshot();
        } else if (strcmp(type->valuestring, "rot") == 0) {
            const cJSON *deg = cJSON_GetObjectItemCaseSensitive(root, "deg");
            if (cJSON_IsNumber(deg)) {
                int d = deg->valueint;
                if (d == 0 || d == 90 || d == 180 || d == 270) s_rot_req = d;
            }
        } else if (strcmp(type->valuestring, "theme") == 0) {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(root, "id");
            if (cJSON_IsNumber(id) && id->valueint >= 0 && id->valueint <= 2) {
                s_theme_req = id->valueint;
            }
        } else if (strcmp(type->valuestring, "open") == 0) {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(root, "id");
            if (cJSON_IsString(id) && id->valuestring && s_state_mtx) {
                if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                    strncpy(s_open_req, id->valuestring, sizeof(s_open_req) - 1);
                    s_open_req[sizeof(s_open_req) - 1] = '\0';
                    xSemaphoreGive(s_state_mtx);
                }
            }
        } else if (strcmp(type->valuestring, "screen") == 0) {
            const cJSON *on = cJSON_GetObjectItemCaseSensitive(root, "on");
            if (cJSON_IsBool(on)) {
                s_screen_req = cJSON_IsTrue(on) ? 1 : 0;
            } else if (cJSON_IsNumber(on)) {
                s_screen_req = (on->valueint != 0) ? 1 : 0;
            }
        } else if (strcmp(type->valuestring, "health") == 0) {
            const cJSON *kind = cJSON_GetObjectItemCaseSensitive(root, "kind");
            const cJSON *mins = cJSON_GetObjectItemCaseSensitive(root, "mins");
            const cJSON *dur  = cJSON_GetObjectItemCaseSensitive(root, "dur");
            if (cJSON_IsString(kind) && kind->valuestring && s_state_mtx) {
                if (xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                    strncpy(s_health_alert.kind, kind->valuestring, sizeof(s_health_alert.kind) - 1);
                    s_health_alert.kind[sizeof(s_health_alert.kind) - 1] = '\0';
                    s_health_alert.mins = cJSON_IsNumber(mins) ? mins->valueint : 45;
                    s_health_alert.dur  = cJSON_IsNumber(dur)  ? dur->valueint  : 30;
                    s_health_pending = true;
                    xSemaphoreGive(s_state_mtx);
                }
            }
        } else if (strcmp(type->valuestring, "vocab") == 0) {
            const cJSON *w   = cJSON_GetObjectItemCaseSensitive(root, "w");
            const cJSON *phn = cJSON_GetObjectItemCaseSensitive(root, "phn");
            const cJSON *m   = cJSON_GetObjectItemCaseSensitive(root, "m");
            const cJSON *e   = cJSON_GetObjectItemCaseSensitive(root, "e");
            const cJSON *ec  = cJSON_GetObjectItemCaseSensitive(root, "ec");
            const cJSON *s   = cJSON_GetObjectItemCaseSensitive(root, "s");
            const cJSON *idx = cJSON_GetObjectItemCaseSensitive(root, "i");
            const cJSON *tot = cJSON_GetObjectItemCaseSensitive(root, "n");
            const cJSON *grp = cJSON_GetObjectItemCaseSensitive(root, "g");
            const cJSON *gt  = cJSON_GetObjectItemCaseSensitive(root, "gt");
            const cJSON *ph  = cJSON_GetObjectItemCaseSensitive(root, "ph");
            const cJSON *dur = cJSON_GetObjectItemCaseSensitive(root, "d");
            const cJSON *p   = cJSON_GetObjectItemCaseSensitive(root, "p");
            if (s_state_mtx && xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                if (cJSON_IsString(w) && w->valuestring) {
                    strncpy(s_vocab.word, w->valuestring, sizeof(s_vocab.word) - 1);
                    s_vocab.word[sizeof(s_vocab.word) - 1] = '\0';
                }
                if (cJSON_IsString(phn) && phn->valuestring) {
                    strncpy(s_vocab.phonetic, phn->valuestring, sizeof(s_vocab.phonetic) - 1);
                    s_vocab.phonetic[sizeof(s_vocab.phonetic) - 1] = '\0';
                } else {
                    s_vocab.phonetic[0] = '\0';
                }
                if (cJSON_IsString(m) && m->valuestring) {
                    strncpy(s_vocab.meaning, m->valuestring, sizeof(s_vocab.meaning) - 1);
                    s_vocab.meaning[sizeof(s_vocab.meaning) - 1] = '\0';
                } else {
                    s_vocab.meaning[0] = '\0';
                }
                if (cJSON_IsString(e) && e->valuestring) {
                    strncpy(s_vocab.example_en, e->valuestring, sizeof(s_vocab.example_en) - 1);
                    s_vocab.example_en[sizeof(s_vocab.example_en) - 1] = '\0';
                } else {
                    s_vocab.example_en[0] = '\0';
                }
                if (cJSON_IsString(ec) && ec->valuestring) {
                    strncpy(s_vocab.example_cn, ec->valuestring, sizeof(s_vocab.example_cn) - 1);
                    s_vocab.example_cn[sizeof(s_vocab.example_cn) - 1] = '\0';
                } else {
                    s_vocab.example_cn[0] = '\0';
                }
                s_vocab.star    = (uint8_t)(cJSON_IsNumber(s) ? s->valueint : 1);
                s_vocab.idx     = (uint16_t)(cJSON_IsNumber(idx) ? idx->valueint : 1);
                s_vocab.total   = (uint16_t)(cJSON_IsNumber(tot) ? tot->valueint : 30);
                s_vocab.group   = (uint16_t)(cJSON_IsNumber(grp) ? grp->valueint : 1);
                s_vocab.groups  = (uint16_t)(cJSON_IsNumber(gt) ? gt->valueint : 1);
                s_vocab.phase   = (uint8_t)(cJSON_IsNumber(ph) ? ph->valueint : 0);
                s_vocab.dur_sec = (uint16_t)(cJSON_IsNumber(dur) && dur->valueint > 0 ? dur->valueint : 6);
                s_vocab.paused  = cJSON_IsNumber(p) ? (p->valueint != 0) : (cJSON_IsBool(p) && cJSON_IsTrue(p));
                s_vocab.rx_ms   = esp_timer_get_time() / 1000;
                s_vocab.valid   = (s_vocab.word[0] != '\0');
                s_vocab_seq++;
                xSemaphoreGive(s_state_mtx);
            }
        } else if (strcmp(type->valuestring, "ai") == 0) {
            const cJSON *st    = cJSON_GetObjectItemCaseSensitive(root, "state");
            const cJSON *app   = cJSON_GetObjectItemCaseSensitive(root, "app");
            const cJSON *title = cJSON_GetObjectItemCaseSensitive(root, "title");
            const cJSON *sub   = cJSON_GetObjectItemCaseSensitive(root, "sub");
            const cJSON *style = cJSON_GetObjectItemCaseSensitive(root, "style");
            const cJSON *color = cJSON_GetObjectItemCaseSensitive(root, "color");
            const cJSON *anim   = cJSON_GetObjectItemCaseSensitive(root, "anim");
            const cJSON *dur    = cJSON_GetObjectItemCaseSensitive(root, "dur");
            const cJSON *sticky = cJSON_GetObjectItemCaseSensitive(root, "sticky");
            if (s_state_mtx && xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                memset(&s_ai_event, 0, sizeof(s_ai_event));
                strncpy(s_ai_event.state, (cJSON_IsString(st) && st->valuestring) ? st->valuestring : "done",
                        sizeof(s_ai_event.state) - 1);
                strncpy(s_ai_event.app, (cJSON_IsString(app) && app->valuestring) ? app->valuestring : "AI",
                        sizeof(s_ai_event.app) - 1);
                if (cJSON_IsString(title) && title->valuestring) {
                    strncpy(s_ai_event.title, title->valuestring, sizeof(s_ai_event.title) - 1);
                }
                if (cJSON_IsString(sub) && sub->valuestring) {
                    strncpy(s_ai_event.sub, sub->valuestring, sizeof(s_ai_event.sub) - 1);
                }
                strncpy(s_ai_event.style, (cJSON_IsString(style) && style->valuestring && style->valuestring[0])
                        ? style->valuestring : "card", sizeof(s_ai_event.style) - 1);
                if (cJSON_IsString(color) && color->valuestring) {
                    strncpy(s_ai_event.color, color->valuestring, sizeof(s_ai_event.color) - 1);
                }
                if (cJSON_IsString(anim) && anim->valuestring) {
                    strncpy(s_ai_event.anim, anim->valuestring, sizeof(s_ai_event.anim) - 1);
                }
                s_ai_event.dur = cJSON_IsNumber(dur) ? dur->valueint : 0;
                bool is_sticky = (s_ai_event.dur < 0);
                if (cJSON_IsBool(sticky)) is_sticky = is_sticky || cJSON_IsTrue(sticky);
                else if (cJSON_IsNumber(sticky)) is_sticky = is_sticky || (sticky->valueint != 0);
                s_ai_event.sticky = is_sticky;
                s_state.ai_working = (strcmp(s_ai_event.state, "working") == 0);
                s_ai_pending = true;
                xSemaphoreGive(s_state_mtx);
            }
        } else if (strcmp(type->valuestring, "apf_begin") == 0) {
            const cJSON *sl = cJSON_GetObjectItemCaseSensitive(root, "slot");
            if (s_apf_begin && cJSON_IsNumber(sl) && sl->valueint >= 0 && sl->valueint < s_apf_max_slots) {
                s_apf_begin(sl->valueint);
            }
        } else if (strcmp(type->valuestring, "apf_chunk") == 0) {
            const cJSON *sl = cJSON_GetObjectItemCaseSensitive(root, "slot");
            const cJSON *b6 = cJSON_GetObjectItemCaseSensitive(root, "b64");
            if (s_apf_chunk && cJSON_IsNumber(sl) && cJSON_IsString(b6) && b6->valuestring) {
                int slot = sl->valueint;
                if (slot >= 0 && slot < s_apf_max_slots) {
                    static uint8_t dec_buf[360];
                    size_t out_len = 0;
                    if (mbedtls_base64_decode(dec_buf, sizeof(dec_buf), &out_len,
                                              (const unsigned char *)b6->valuestring,
                                              strlen(b6->valuestring)) == 0 && out_len > 0) {
                        s_apf_chunk(slot, dec_buf, out_len);
                    }
                }
            }
        } else if (strcmp(type->valuestring, "apf_end") == 0) {
            const cJSON *sl = cJSON_GetObjectItemCaseSensitive(root, "slot");
            if (s_apf_end && cJSON_IsNumber(sl) && sl->valueint >= 0 && sl->valueint < s_apf_max_slots) {
                s_apf_end(sl->valueint);
            }
        } else if (strcmp(type->valuestring, "pet_reset") == 0) {
            if (s_apf_reset) s_apf_reset();
        }
    }

    cJSON_Delete(root);
}

bool desk_link_get_vocab(desk_vocab_t *out, uint32_t *out_seq)
{
    if (!out) return false;
    bool valid = false;
    if (s_state_mtx && xSemaphoreTake(s_state_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        *out = s_vocab;
        if (out_seq) *out_seq = s_vocab_seq;
        valid = s_vocab.valid;
        xSemaphoreGive(s_state_mtx);
    } else {
        memset(out, 0, sizeof(*out));
        if (out_seq) *out_seq = 0;
    }
    return valid;
}

void desk_link_send_vocab_act(const char *act)
{
    if (!act || !act[0]) return;
    char payload[64];
    snprintf(payload, sizeof(payload), "{\"t\":\"vocab_act\",\"a\":\"%s\"}", act);
    desk_link_send_json(payload);
}

static void desk_link_rx_task(void *arg)
{
    (void)arg;
    static char line[RX_LINE_MAX];
    size_t line_len = 0;
    uint8_t chunk[64];

    while (1) {
        int n = usb_serial_jtag_read_bytes(chunk, sizeof(chunk), pdMS_TO_TICKS(100));
        if (n <= 0) continue;

        for (int i = 0; i < n; ++i) {
            char c = (char)chunk[i];
            if (c == '\r') continue;
            if (c == '\n') {
                line[line_len] = '\0';
                char *p = strstr(line, FRAME_PREFIX);
                if (p) {
                    handle_frame(p + FRAME_PREFIX_LEN);
                }
                line_len = 0;
            } else if (line_len < RX_LINE_MAX - 1) {
                line[line_len++] = c;
            } else {
                line_len = 0;
            }
        }
    }
}

esp_err_t desk_link_init(void)
{
    if (s_tx_mtx) return ESP_OK;

    usb_serial_jtag_driver_config_t cfg = {
        .tx_buffer_size = 1024,
        .rx_buffer_size = 1024,
    };
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "usb_serial_jtag_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }

    s_tx_mtx = xSemaphoreCreateMutex();
    s_state_mtx = xSemaphoreCreateMutex();
    if (!s_tx_mtx || !s_state_mtx) return ESP_ERR_NO_MEM;

    BaseType_t ok = xTaskCreate(desk_link_rx_task, "desk_link", 4096, NULL, 4, NULL);
    if (ok != pdPASS) return ESP_ERR_NO_MEM;

    ESP_LOGI(TAG, "desk_link ready (USB-Serial/JTAG)");
    return ESP_OK;
}
