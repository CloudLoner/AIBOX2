#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_SPRITE_W           220
#define PET_SPRITE_H           176
#define PET_SPRITE_CNT         12   /* 内置奶白布丁猫 12 组精绘表情 */
#define PET_STATE_CNT          7    /* 7 大宠物工作联动状态 */
#define PET_VARIANTS_PER_STATE 8    /* 每个宠物状态最多支持 8 套表情轮换 */
#define PET_NOTIFY_CAT_CNT     10   /* 10 大语义通知动画类别 */
#define PET_NOTIFY_VARIANTS    4    /* 每个通知类别最多支持 4 套轮换 (name.gif 或 name_1..4.gif) */
#define PET_BASE_NOTIFY        (PET_STATE_CNT * PET_VARIANTS_PER_STATE) /* 56 */
#define PET_SPRITE_MAX         (PET_BASE_NOTIFY + PET_NOTIFY_CAT_CNT * PET_NOTIFY_VARIANTS) /* 96 槽位 */
#define PET_SPRITE_BYTES       (PET_SPRITE_W * PET_SPRITE_H * 2)

/* 状态与语义通知基址 */
enum {
    PET_BASE_CODING    = 0,   /* 0..7   : coding_1    .. coding_8    */
    PET_BASE_IDLE      = 8,   /* 8..15  : idle_1      .. idle_8      */
    PET_BASE_HOT       = 16,  /* 16..23 : hot_1       .. hot_8       */
    PET_BASE_AI        = 24,  /* 24..31 : ai_1        .. ai_8        */
    PET_BASE_OFFWORK   = 32,  /* 32..39 : offwork_1   .. offwork_8   */
    PET_BASE_HAPPY     = 40,  /* 40..47 : happy_1     .. happy_8     */
    PET_BASE_DIZZY     = 48,  /* 48..55 : dizzy_1     .. dizzy_8     */
    /* 10 大语义通知动画（每类 4 槽：name.gif 等同 name_1.gif，多套加 _2/_3/_4） */
    PET_BASE_CALL      = 56,  /* 56..59 : call        / call_1..4      (来电/会议) */
    PET_BASE_CONFIRM   = 60,  /* 60..63 : confirm     / confirm_1..4   (审批/确认) */
    PET_BASE_SUCCESS   = 64,  /* 64..67 : success     / success_1..4   (成功/完成) */
    PET_BASE_ALERT     = 68,  /* 68..71 : alert       / alert_1..4     (告警/报错) */
    PET_BASE_WATER     = 72,  /* 72..75 : water       / water_1..4     (喝水提醒) */
    PET_BASE_REST      = 76,  /* 76..79 : rest        / rest_1..4      (起身/护眼) */
    PET_BASE_DELIVERY  = 80,  /* 80..83 : delivery    / delivery_1..4  (外卖/快递) */
    PET_BASE_MESSAGE   = 84,  /* 84..87 : message     / message_1..4   (消息/邮件) */
    PET_BASE_BUILD     = 88,  /* 88..91 : build       / build_1..4     (构建/运行) */
    PET_BASE_CELEBRATE = 92,  /* 92..95 : celebrate   / celebrate_1..4 (庆祝/下班) */
};

typedef struct {
    const uint8_t *data;
    size_t         len;
} pet_sprite_z_t;

extern const pet_sprite_z_t g_pet_builtin_sprites[PET_SPRITE_CNT];

/* 供全局动画通知浮层（style="anim"）动态加载任意槽位的多帧动图 */
int  pet_resolve_notify_slot(const char *anim_name);
bool pet_load_notify_anim(int slot, const uint16_t **out_frames, uint16_t *out_delays, int *out_cnt);
void pet_notify_anim_end(void);

#ifdef __cplusplus
}
#endif
