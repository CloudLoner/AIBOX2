/*
 * I2C @0x19 三轴重力加速度计驱动（兼容 SC7A20 / LIS3DH / LIS2DH12）
 * 用于工位横屏(320x240) / 竖屏(240x320) 自动旋转检测
 */
#include "board.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include <stdlib.h>

static const char *TAG = "imu";
#define IMU_I2C_ADDR    0x19
#define REG_WHO_AM_I    0x0F
#define REG_CTRL1       0x20
#define REG_CTRL4       0x23
#define REG_OUT_X_L     0x28

static i2c_master_dev_handle_t s_imu_dev = NULL;
static uint8_t s_who_am_i = 0;

static esp_err_t imu_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_imu_dev, buf, 2, 50);
}

static esp_err_t imu_read_regs(uint8_t reg, uint8_t *out, size_t len)
{
    uint8_t r = (len > 1) ? (uint8_t)(reg | 0x80) : reg; /* auto-increment */
    return i2c_master_transmit_receive(s_imu_dev, &r, 1, out, len, 50);
}

esp_err_t board_imu_init(void)
{
    if (s_imu_dev) return ESP_OK;
    i2c_master_bus_handle_t bus = board_i2c_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;

    if (i2c_master_probe(bus, IMU_I2C_ADDR, 30) != ESP_OK) {
        ESP_LOGW(TAG, "no IMU found @0x%02X", IMU_I2C_ADDR);
        return ESP_ERR_NOT_FOUND;
    }

    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = IMU_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &cfg, &s_imu_dev);
    if (err != ESP_OK) return err;

    if (imu_read_regs(REG_WHO_AM_I, &s_who_am_i, 1) == ESP_OK) {
        const char *chip = (s_who_am_i == 0x11) ? "SC7A20" :
                           (s_who_am_i == 0x33) ? "LIS3DH/LIS2DH12" : "unknown";
        ESP_LOGI(TAG, "IMU @0x%02X WHO_AM_I=0x%02X (%s)", IMU_I2C_ADDR, s_who_am_i, chip);
    }

    /* CTRL_REG1: 50Hz, normal mode, XYZ enable (0x47); CTRL_REG4: BDU=1, ±2g, HR=1 (0x88) */
    imu_write_reg(REG_CTRL1, 0x47);
    imu_write_reg(REG_CTRL4, 0x88);
    return ESP_OK;
}

bool board_imu_ready(void)
{
    return s_imu_dev != NULL;
}

uint8_t board_imu_who_am_i(void)
{
    return s_who_am_i;
}

bool board_imu_read_xyz(int16_t *ax, int16_t *ay, int16_t *az)
{
    if (!s_imu_dev) return false;
    uint8_t raw[6] = {0};
    if (imu_read_regs(REG_OUT_X_L, raw, 6) != ESP_OK) return false;

    int16_t x = (int16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
    int16_t y = (int16_t)((uint16_t)raw[2] | ((uint16_t)raw[3] << 8));
    int16_t z = (int16_t)((uint16_t)raw[4] | ((uint16_t)raw[5] << 8));
    /* 右移 4 位得到 12-bit 有符号加速度值（约 ±1024 = ±1g） */
    if (ax) *ax = (int16_t)(x >> 4);
    if (ay) *ay = (int16_t)(y >> 4);
    if (az) *az = (int16_t)(z >> 4);
    return true;
}
