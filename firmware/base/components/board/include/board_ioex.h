#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

/*
 * TCA9555（丝印 XL9555）16 位 IO 扩展器 —— 自实现极简驱动
 * 寄存器：0x00/0x01 输入口, 0x02/0x03 输出口, 0x06/0x07 方向(1=输入)
 * 之所以不用 esp_io_expander 组件：本工程要能在无组件仓库的离线环境构建。
 */
esp_err_t ioex_init(i2c_master_bus_handle_t bus, uint8_t addr7);

/* mask 为 16 位引脚掩码（bitN = Pn） */
esp_err_t ioex_set_dir(uint16_t pin_mask, bool output);
esp_err_t ioex_write(uint16_t pin_mask, uint8_t level);
esp_err_t ioex_read(uint16_t *out_val);          /* 读全部 16 位输入电平 */
esp_err_t ioex_write_all(uint16_t value);        /* 直接写两路输出锁存 */
