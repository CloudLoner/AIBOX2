#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     host_online;
    bool     sys_valid;
    bool     pc_active;     /* 最近 15 秒内有键鼠操作 */
    bool     ai_working;    /* Copilot/Claude 正在执行中 */
    int      cpu_pct;       /* 0..100 */
    int      mem_pct;       /* 0..100 */
    uint32_t rx_kbps;       /* KB/s */
    uint32_t tx_kbps;       /* KB/s */

    bool     weather_valid;
    int      temp_c;
    int      feels_c;
    int      humid_pct;
    int      wind_kmh;
    int      high_c;
    int      low_c;
    char     cond[12];      /* Sunny / Cloudy / Fog / Rain / Snow / Storm */
    char     city[16];      /* e.g. SH / Shanghai */

    int      off_work_hour; /* 默认 18 */
    int      off_work_min;  /* 默认 30 */
} desk_state_t;

/* 初始化 USB-Serial/JTAG 双向桌搭协议链路（@AIBOX:{...}\n） */
esp_err_t desk_link_init(void);

/* 向上位机发送一条 JSON 协议帧（自动加 @AIBOX: 前缀和换行） */
void desk_link_send_json(const char *json_payload);

/* 上报当前屏幕所处视图 ID（供 PC 伴侣按需采集） */
void desk_link_send_view(const char *view_id);

/* 上报物理按键事件 */
void desk_link_send_key(uint8_t key_mask);

/* 线程安全获取最新 PC 推送状态快照 */
void desk_link_get_state(desk_state_t *out);

/* 是否已与 PC 伴侣成功握手过 */
bool desk_link_host_online(void);

/* 注册屏幕 RGB565 镜像帧缓冲（供 @AIBOX:{"t":"shot"} 串口截屏） */
void desk_link_register_fb(const uint16_t *fb_rgb565, int width, int height);

/* 消费上位机下发的旋转指令（-1 = 无请求，否则返回 0/90/180/270） */
int desk_link_take_rot_req(void);

/* 消费上位机下发的主题切换指令（-1 = 无请求，否则返回 0/1/2） */
int desk_link_take_theme_req(void);

/* 消费上位机下发的页面导航指令（如 "home"/"overview"/"clock"/"weather"/"monitor"/"timer"/"settings"） */
bool desk_link_take_open_req(char *out_id, size_t len);

/* 消费上位机下发的息屏/亮屏指令（-1 = 无请求，0 = 熄屏，1 = 亮屏） */
int desk_link_take_screen_req(void);

typedef struct {
    char kind[16]; /* "water" | "sit" | "offwork" */
    int  mins;
    int  dur;      /* 通知显示秒数，0 = 默认 30 秒 */
} desk_health_alert_t;

/* 消费上位机下发的健康/工位节奏提醒 */
bool desk_link_take_health_alert(desk_health_alert_t *out);

/* 向上位机回传健康提醒已确认（按 kind 独立重置本轮活跃计时） */
void desk_link_send_health_ack(const char *kind);

typedef struct {
    char state[12]; /* working | need_ok | done | error | idle */
    char app[16];   /* Copilot | Claude | Cursor | Build | AI */
    char title[36];
    char sub[44];
    char style[10]; /* card (文字弹窗) | flash (闪烁通知) | anim (动画通知) */
    char color[12]; /* blue | green | orange | red | purple | pink */
    char anim[16];  /* happy | ai | offwork | hot | dizzy | coding | idle | notify_1..8 */
    int  dur;       /* 显示秒数，0 使用默认时长，<0 等同 sticky=true */
    bool sticky;    /* true = 必须手动按设备任意键取消（不自动超时关闭） */
} desk_ai_event_t;

/* 消费上位机转发的 AI 编程状态（Copilot / Claude Code / Webhook） */
bool desk_link_take_ai_event(desk_ai_event_t *out);

typedef struct {
    bool     valid;
    char     word[64];
    char     phonetic[64];
    char     meaning[144];
    char     example_en[160];
    char     example_cn[144];
    uint8_t  star;        /* 1..5 */
    uint16_t idx;         /* 组内第几个 (1..total) */
    uint16_t total;       /* 本组总数 (通常 30) */
    uint16_t group;       /* 当前组号 (1..groups) */
    uint16_t groups;      /* 总组数 */
    uint8_t  phase;       /* 0 = 单词+释义, 1 = 例句 */
    uint16_t dur_sec;     /* 当前阶段显示时长(秒) */
    bool     paused;      /* 是否暂停自动轮播 */
    int64_t  rx_ms;       /* 本地收到该帧的时间戳(ms) */
} desk_vocab_t;

/* 线程安全获取最新英语单词状态与递增序号 */
bool desk_link_get_vocab(desk_vocab_t *out, uint32_t *out_seq);

/* 向上位机上报单词页按键动作（"prev" | "next" | "toggle"） */
void desk_link_send_vocab_act(const char *act);

/* 注册宠物动图包（.apf 持久化到 11MB storage 分区）串口写入回调 */
typedef bool (*desk_apf_begin_fn_t)(int slot);
typedef bool (*desk_apf_chunk_fn_t)(int slot, const uint8_t *data, size_t len);
typedef void (*desk_apf_end_fn_t)(int slot);
typedef void (*desk_apf_reset_fn_t)(void);
void desk_link_register_apf_ops(int max_slots,
                                desk_apf_begin_fn_t on_begin,
                                desk_apf_chunk_fn_t on_chunk,
                                desk_apf_end_fn_t on_end,
                                desk_apf_reset_fn_t on_reset);

#ifdef __cplusplus
}
#endif
