#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "esp_lcd_types.h"

/* 按键位掩码 */
#define KEY_LEFT    (1u << 0)
#define KEY_MIDDLE  (1u << 1)
#define KEY_RIGHT   (1u << 2)
#define KEY_BACK    (1u << 3)   /* 独立返回键（XIO_KEY_Q / P6） */

#ifdef __cplusplus
extern "C" {
#endif

/* 板级初始化：I2C → IO 扩展器 → 背光 → LCD → 按键 → 电源状态 */
esp_err_t board_init(void);
esp_err_t board_lcd_init(void);

i2c_master_bus_handle_t board_i2c_bus(void);
esp_lcd_panel_handle_t  board_lcd_panel(void);
esp_lcd_panel_io_handle_t board_lcd_io(void);

/* 背光 0~100 */
void board_backlight_set(uint8_t percent);
uint8_t board_backlight_get(void);

/* 轮询按键（20ms 周期调用），返回按键事件位掩码（含消抖） */
uint8_t board_key_poll(void);
/* 当前稳定电平（未消抖完成前不更新），用于长按判定 */
uint8_t board_key_state(void);

/* IO 扩展器读写（线程安全） */
esp_err_t board_xio_write(uint16_t pin_mask, uint8_t level);
esp_err_t board_xio_set_dir(uint16_t pin_mask, bool output);
uint8_t   board_xio_read(uint16_t pin_mask);

/* 电源 */
bool       board_on_battery(void);        /* true=电池供电, false=USB */
esp_err_t  board_power_off(void);         /* 关自锁电源（电池模式下真正断电） */
int        board_battery_percent(void);   /* -1 = 暂不可用（见实现注释） */
esp_err_t  board_power_init_adc(void);

/* 重力加速度计（I2C @0x19，兼容 SC7A20 / LIS3DH） */
esp_err_t  board_imu_init(void);
bool       board_imu_ready(void);
uint8_t    board_imu_who_am_i(void);
bool       board_imu_read_xyz(int16_t *ax, int16_t *ay, int16_t *az);

#ifdef __cplusplus
}
#endif
