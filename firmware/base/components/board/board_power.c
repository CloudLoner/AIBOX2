/*
 * 电源：供电来源判断、电池电压/电量、软关机
 *
 * 采样要点（该板硬件特性，勿改）：
 *   电池电压走 GPIO1/ADC1_CH0，但采样前必须把 XIO_CHG_CTRL 拉低 500ms，
 *   否则分压通路不导通、读到的是噪声。采完再把 CHG_CTRL 切回输入态。
 */
#include "board.h"
#include "board_pins.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board_power";

static adc_oneshot_unit_handle_t s_adc = NULL;
static uint16_t s_bat_adc = 0;
static int      s_bat_percent = -1;
static bool     s_on_battery = false;

/* 电压 → 电量 映射表（由实测标定，保留原表） */
typedef struct { uint16_t adc; uint8_t level; } bat_point_t;
static const bat_point_t kBatTable[] = {
    {2696,   0},   /* 3.48V */
    {2724,  20},   /* 3.53V */
    {2861,  40},   /* 3.70V */
    {3038,  60},   /* 3.90V */
    {3150,  80},   /* 4.02V */
    {3280, 100},   /* 4.14V */
};
#define BAT_TABLE_LEN (sizeof(kBatTable) / sizeof(kBatTable[0]))

esp_err_t board_power_init_adc(void)
{
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BAT_ADC_UNIT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_cfg, &s_adc), TAG, "adc unit");

    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten = BAT_ADC_ATTEN,
        .bitwidth = ADC_BITWIDTH_12,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, BAT_ADC_CHANNEL, &ch_cfg),
                        TAG, "adc channel");

    /* CHRG 输入：0=USB 供电，1=电池 */
    s_on_battery = board_xio_read((uint16_t)1 << XIO_CHRG) != 0;
    return ESP_OK;
}

bool board_on_battery(void)
{
    return s_on_battery;
}

static void battery_sample(void)
{
    if (!s_adc) return;

    /* CHG_CTRL 默认是输入态，必须切成输出才能拉低 */
    board_xio_set_dir((uint16_t)1 << XIO_CHG_CTRL, true);
    board_xio_write((uint16_t)1 << XIO_CHG_CTRL, 0);
    vTaskDelay(pdMS_TO_TICKS(500));

    int raw = 0;
    uint32_t sum = 0;
    for (int i = 0; i < 10; i++) {
        if (adc_oneshot_read(s_adc, BAT_ADC_CHANNEL, &raw) == ESP_OK) {
            sum += (uint32_t)raw;
        }
    }
    board_xio_set_dir((uint16_t)1 << XIO_CHG_CTRL, false);

    uint16_t avg = (uint16_t)(sum / 10);
    s_bat_adc = avg;

    if (avg <= kBatTable[0].adc) {
        s_bat_percent = 0;
    } else if (avg >= kBatTable[BAT_TABLE_LEN - 1].adc) {
        s_bat_percent = 100;
    } else {
        for (size_t i = 0; i + 1 < BAT_TABLE_LEN; i++) {
            if (avg >= kBatTable[i].adc && avg < kBatTable[i + 1].adc) {
                float r = (float)(avg - kBatTable[i].adc) /
                          (float)(kBatTable[i + 1].adc - kBatTable[i].adc);
                s_bat_percent = kBatTable[i].level +
                                (int)(r * (kBatTable[i + 1].level - kBatTable[i].level));
                break;
            }
        }
    }
    s_on_battery = board_xio_read((uint16_t)1 << XIO_CHRG) != 0;
    ESP_LOGD(TAG, "bat adc=%u level=%d%% %s", avg, s_bat_percent,
             s_on_battery ? "battery" : "usb");
}

/* 电量查询：内部自带 5s 节流，可直接在 UI 定时器里调用 */
int board_battery_percent(void)
{
    static int64_t last_ms = 0;
    int64_t now = esp_timer_get_time() / 1000;
    if (now - last_ms > 5000) {
        last_ms = now;
        battery_sample();
    }
    return s_on_battery ? s_bat_percent : 100;
}

esp_err_t board_power_off(void)
{
    if (!s_on_battery) {
        ESP_LOGW(TAG, "USB powered: soft-off latching is not effective");
        return ESP_ERR_NOT_SUPPORTED;
    }
    ESP_LOGI(TAG, "powering off");
    board_backlight_set(0);
    vTaskDelay(pdMS_TO_TICKS(50));
    board_xio_set_dir((uint16_t)1 << XIO_CHG_CTRL, true);
    board_xio_write((uint16_t)1 << XIO_CHG_CTRL, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    board_xio_write((uint16_t)1 << XIO_SYS_POW, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    return ESP_OK;   /* 正常情况这里已经断电了 */
}
