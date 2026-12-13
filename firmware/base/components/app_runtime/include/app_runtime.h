#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "lvgl.h"

/*
 * 应用运行时：所有“功能”都是这里的一个 app 描述符。
 * 生命周期只在 ui_task 上下文回调，禁止在回调里阻塞。
 * 本组件不依赖 ui —— 容器由调用方（ui）传入，避免组件循环依赖。
 */
typedef struct {
    const char *id;                       /* 唯一短标识，用于 NVS 记住上次运行 */
    const char *name;                     /* 启动器显示名 */
    const char *subtitle;                 /* 图标下的小字，可 NULL */
    lv_obj_t *(*on_create)(lv_obj_t *parent);   /* 返回根容器 */
    void      (*on_destroy)(void);
    bool      (*on_key)(uint8_t key_mask);      /* 返回 true 表示已消费 */
} app_desc_t;

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_runtime_init(void);

/* 注册顺序 = 启动器图标顺序 */
esp_err_t app_runtime_register(const app_desc_t *app);

int               app_runtime_count(void);
const app_desc_t *app_runtime_at(int idx);
const app_desc_t *app_runtime_current(void);
const char       *app_runtime_last_id(void);

/* 在 parent 里创建应用界面；返回 true 表示进入成功 */
bool app_runtime_launch(int idx, lv_obj_t *parent);
bool app_runtime_back(void);          /* 调用 on_destroy 并清空状态，界面由 ui 清 */
bool app_runtime_in_app(void);

#ifdef __cplusplus
}
#endif
