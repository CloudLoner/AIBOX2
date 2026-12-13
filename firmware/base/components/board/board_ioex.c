#include "board_ioex.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "ioex";

#define REG_INPUT0   0x00
#define REG_INPUT1   0x01
#define REG_OUTPUT0  0x02
#define REG_OUTPUT1  0x03
#define REG_CFG0     0x06
#define REG_CFG1     0x07

static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t s_lock = NULL;
static uint16_t s_out_shadow = 0x0000;
static uint16_t s_cfg_shadow = 0xFFFF;   /* 全输入 */

static esp_err_t reg_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
}

static esp_err_t reg_read(uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, val, 1, 50);
}

esp_err_t ioex_init(i2c_master_bus_handle_t bus, uint8_t addr7)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr7,
        .scl_speed_hz = 100000,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &s_dev), TAG, "add device");

    s_out_shadow = 0x0000;
    s_cfg_shadow = 0xFFFF;
    ESP_RETURN_ON_ERROR(reg_write(REG_CFG0, 0xFF), TAG, "cfg0");
    ESP_RETURN_ON_ERROR(reg_write(REG_CFG1, 0xFF), TAG, "cfg1");
    ESP_RETURN_ON_ERROR(reg_write(REG_OUTPUT0, 0x00), TAG, "out0");
    ESP_RETURN_ON_ERROR(reg_write(REG_OUTPUT1, 0x00), TAG, "out1");
    ESP_LOGI(TAG, "TCA9555 ready @0x%02X", addr7);
    return ESP_OK;
}

esp_err_t ioex_set_dir(uint16_t pin_mask, bool output)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err;
    if (output) s_cfg_shadow &= (uint16_t)~pin_mask;   /* 0 = 输出 */
    else        s_cfg_shadow |= pin_mask;              /* 1 = 输入 */

    err = reg_write(REG_CFG0, (uint8_t)(s_cfg_shadow & 0xFF));
    if (err == ESP_OK) err = reg_write(REG_CFG1, (uint8_t)(s_cfg_shadow >> 8));
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t ioex_write(uint16_t pin_mask, uint8_t level)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (level) s_out_shadow |= pin_mask;
    else       s_out_shadow &= (uint16_t)~pin_mask;

    esp_err_t err = reg_write(REG_OUTPUT0, (uint8_t)(s_out_shadow & 0xFF));
    if (err == ESP_OK) err = reg_write(REG_OUTPUT1, (uint8_t)(s_out_shadow >> 8));
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t ioex_write_all(uint16_t value)
{
    if (!s_dev) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_out_shadow = value;
    esp_err_t err = reg_write(REG_OUTPUT0, (uint8_t)(value & 0xFF));
    if (err == ESP_OK) err = reg_write(REG_OUTPUT1, (uint8_t)(value >> 8));
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t ioex_read(uint16_t *out_val)
{
    if (!s_dev || !out_val) return ESP_ERR_INVALID_ARG;
    uint8_t lo = 0, hi = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t err = reg_read(REG_INPUT0, &lo);
    if (err == ESP_OK) err = reg_read(REG_INPUT1, &hi);
    xSemaphoreGive(s_lock);
    if (err == ESP_OK) *out_val = (uint16_t)(lo | (hi << 8));
    return err;
}
