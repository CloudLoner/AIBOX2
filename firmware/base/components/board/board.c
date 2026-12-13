/*
 * 板级基础：I2C、TCA9555 IO 扩展器、背光 PWM、按键扫描
 */
#include "board.h"
#include "board_ioex.h"
#include "board_pins.h"

#include "driver/ledc.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "board";

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static bool s_io_ready = false;

static uint8_t s_bl_percent = 60;
static uint8_t s_key_state = 0;
static uint8_t s_key_cnt[4] = {0, 0, 0, 0};
static uint8_t s_key_q_idle = 1; /* 启动时自动采样 XIO_KEY_Q 静止电平 */

/* ------------------------------------------------------------------ I2C */
static esp_err_t i2c_init(void)
{
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_I2C_SDA,
        .scl_io_num = PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = { .enable_internal_pullup = 1 },
    };
    return i2c_new_master_bus(&cfg, &s_i2c_bus);
}

/* --------------------------------------------------------- IO 扩展器 */
static esp_err_t io_expander_init(void)
{
    /* 扫描 I2C_NUM_0 全部挂载设备（确认 TCA9555 / ES8389 / 是否有 IMU 重力感应器） */
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        if (i2c_master_probe(s_i2c_bus, addr, 20) == ESP_OK) {
            ESP_LOGI(TAG, "I2C device found @0x%02X", addr);
        }
    }
    ESP_RETURN_ON_ERROR(ioex_init(s_i2c_bus, TCA9555_I2C_ADDR), TAG, "tca9555 not found");
    s_io_ready = true;

#if defined(BOARD_SKIP_POWER_SEQ)
    /* 诊断用：只初始化扩展器，不写方向与上电时序 */
    ESP_LOGW(TAG, "BOARD_SKIP_POWER_SEQ: power sequence skipped");
    return ESP_OK;
#endif

    /* 输出：SBU/USB_SEL/SPK_EN/SYS_POW/VBUS_EN/EN_4G/EN_3V3A；其余为输入 */
    ESP_LOGI(TAG, "xio dir: output mask");
    ESP_RETURN_ON_ERROR(ioex_set_dir(XIO_OUTPUT_MASK, true), TAG, "dir out");
    ESP_LOGI(TAG, "xio dir: input mask");
    ESP_RETURN_ON_ERROR(ioex_set_dir(XIO_INPUT_MASK, false), TAG, "dir in");

    /* 上电顺序：3V3A -> 功放 -> USB 选择 -> 系统自锁；VBUS 关闭。
       每一步都打日志，便于在 USB 掉线时定位是哪一引脚导致的。 */
    static const struct {
        uint16_t pin;
        uint8_t level;
        const char *name;
    } seq[] = {
        { XIO_EN_3V3A, 1, "3v3a=1" },
        { XIO_EN_4G,   1, "en_4g=1" },
        { XIO_SPK_EN,  1, "spk_en=1" },
        { XIO_USB_SEL, 1, "usb_sel=1" },
        { XIO_VBUS_EN, 0, "vbus_en=0" },
        { XIO_SYS_POW, 1, "sys_pow=1" },
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i) {
        ESP_LOGI(TAG, "power step %u: %s", (unsigned)i, seq[i].name);
        esp_err_t err = ioex_write((uint16_t)1 << seq[i].pin, seq[i].level);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "power step %u failed: %s (0x%x)", (unsigned)i, seq[i].name, (int)err);
            return err;
        }
        ESP_LOGI(TAG, "power step %u done", (unsigned)i);
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    return ESP_OK;
}

esp_err_t board_xio_write(uint16_t pin_mask, uint8_t level)
{
    if (!s_io_ready) return ESP_ERR_INVALID_STATE;
    return ioex_write(pin_mask, level);
}

esp_err_t board_xio_set_dir(uint16_t pin_mask, bool output)
{
    if (!s_io_ready) return ESP_ERR_INVALID_STATE;
    return ioex_set_dir(pin_mask, output);
}

uint8_t board_xio_read(uint16_t pin_mask)
{
    if (!s_io_ready) return 0;
    uint16_t val = 0;
    if (ioex_read(&val) != ESP_OK) return 0;
    return (uint8_t)((val & pin_mask) ? 1 : 0);
}

/* -------------------------------------------------------------- 背光 */
static void backlight_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));

    ledc_channel_config_t c = {
        .gpio_num = PIN_LCD_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

void board_backlight_set(uint8_t percent)
{
    if (percent > 100) percent = 100;
    s_bl_percent = percent;
    uint32_t duty = (uint32_t)(percent * 1023 / 100);
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

uint8_t board_backlight_get(void)
{
    return s_bl_percent;
}

/* -------------------------------------------------------------- 按键 */
static void keys_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_KEY_R,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    /* 采样 XIO_KEY_Q（返回键 P6）静止电平，自动适配低有效/高有效 */
    s_key_q_idle = board_xio_read((uint16_t)1 << XIO_KEY_Q);
    ESP_LOGI(TAG, "keys ready (L=%u Q=%u M=%u R=%d)",
             board_xio_read((uint16_t)1 << XIO_KEY_L),
             s_key_q_idle,
             board_xio_read((uint16_t)1 << XIO_KEY_M),
             gpio_get_level(PIN_KEY_R));
}

/*
 * 每 10~20ms 调用一次，连续 3 次采样一致才认，返回“本次按下”的边沿位掩码。
 * 左键（P5）低有效，右键（GPIO0）低有效，中键（P7）高有效，返回键（P6）偏离静止电平即按下。
 */
uint8_t board_key_poll(void)
{
    uint8_t raw = 0;
    if (gpio_get_level(PIN_KEY_R) == 0)                        raw |= KEY_RIGHT;
    if (board_xio_read((uint16_t)1 << XIO_KEY_L) == 0)         raw |= KEY_LEFT;
    /* 原厂硬件实测：XIO_KEY_M（中键）按下为高电平 1，与左键极性相反 */
    if (board_xio_read((uint16_t)1 << XIO_KEY_M) != 0)         raw |= KEY_MIDDLE;
    if (board_xio_read((uint16_t)1 << XIO_KEY_Q) != s_key_q_idle) raw |= KEY_BACK;

    uint8_t pressed = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t mask = 1u << i;
        if (raw & mask) {
            if (++s_key_cnt[i] >= 3 && !(s_key_state & mask)) {
                s_key_state |= mask;
                pressed |= mask;
            }
        } else {
            s_key_cnt[i] = 0;
            s_key_state &= ~mask;
        }
    }
    return pressed;
}

uint8_t board_key_state(void)
{
    return s_key_state;
}

/* -------------------------------------------------------------- 初始化 */
esp_err_t board_init(void)
{
    ESP_RETURN_ON_ERROR(i2c_init(), TAG, "i2c init");
    ESP_RETURN_ON_ERROR(io_expander_init(), TAG, "io expander init");
    backlight_init();
    board_backlight_set(s_bl_percent);
    keys_init();
    ESP_RETURN_ON_ERROR(board_lcd_init(), TAG, "lcd init");
    ESP_RETURN_ON_ERROR(board_power_init_adc(), TAG, "power adc init");
    board_imu_init(); /* 可选：初始化重力感应器，未接也不阻塞启动 */
    ESP_LOGI(TAG, "%s ready (backlight %u%%, %s power)",
             BOARD_NAME, s_bl_percent, board_on_battery() ? "battery" : "usb");
    return ESP_OK;
}

i2c_master_bus_handle_t board_i2c_bus(void) { return s_i2c_bus; }
