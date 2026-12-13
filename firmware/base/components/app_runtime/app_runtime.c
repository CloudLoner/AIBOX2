#include "app_runtime.h"
#include "sys_core.h"

#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "app_rt";
#define MAX_APPS 12

static const app_desc_t *s_apps[MAX_APPS];
static int  s_count = 0;
static int  s_current = -1;
static char s_last_id[24] = "";

esp_err_t app_runtime_register(const app_desc_t *app)
{
    if (!app || !app->id || !app->name || !app->on_create) return ESP_ERR_INVALID_ARG;
    if (s_count >= MAX_APPS) return ESP_ERR_NO_MEM;
    s_apps[s_count++] = app;
    ESP_LOGI(TAG, "registered app: %s (%d)", app->name, s_count);
    return ESP_OK;
}

int               app_runtime_count(void)   { return s_count; }
const app_desc_t *app_runtime_at(int idx)   { return (idx >= 0 && idx < s_count) ? s_apps[idx] : NULL; }
const app_desc_t *app_runtime_current(void) { return app_runtime_at(s_current); }
const char       *app_runtime_last_id(void) { return s_last_id; }
bool              app_runtime_in_app(void)  { return s_current >= 0; }

bool app_runtime_launch(int idx, lv_obj_t *parent)
{
    if (idx < 0 || idx >= s_count || !parent) return false;
    if (s_current >= 0) return false;          /* 已在应用内，先 back */

    const app_desc_t *app = s_apps[idx];
    if (!app->on_create(parent)) {
        ESP_LOGE(TAG, "app %s create failed", app->id);
        return false;
    }
    s_current = idx;
    snprintf(s_last_id, sizeof(s_last_id), "%s", app->id);
    cfg_set_str("ui", "last_app", s_last_id);
    ESP_LOGI(TAG, "launch %s", app->id);
    return true;
}

bool app_runtime_back(void)
{
    if (s_current < 0) return false;
    const app_desc_t *app = s_apps[s_current];
    if (app->on_destroy) app->on_destroy();
    s_current = -1;
    cfg_set_str("ui", "last_app", "");
    return true;
}

esp_err_t app_runtime_init(void)
{
    cfg_get_str("ui", "last_app", s_last_id, sizeof(s_last_id), "");
    return ESP_OK;
}
