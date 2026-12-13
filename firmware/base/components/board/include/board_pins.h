#pragma once
/*
 * ============================================================================
 *  AI BOX2 (ATK-DNESP32S3-BOX2-WIFI) 引脚定义  —— 唯一权威来源
 * ----------------------------------------------------------------------------
 *  来源：正点原子 AI BOX2 实物对应的小智 AI 开源固件板级配置
 *        github.com/78/xiaozhi-esp32  main/boards/alientek/atk-dnesp32s3-box2-wifi/config.h
 *  说明：这份 pinmap 与出货固件一致，可直接驱动实物。
 *        如与正点原子原理图有出入，以原理图为准，并只改本文件。
 * ============================================================================
 */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "hal/adc_types.h"

/* ------------------------------------------------------------------ 音频 */
/* 编解码：ES8389（I2C 控制 + I2S 数据），功放使能走 IO 扩展器 XIO_SPK_EN */
#define PIN_AUDIO_MCLK      38
#define PIN_AUDIO_BCLK      40
#define PIN_AUDIO_WS        42
#define PIN_AUDIO_DOUT      41   /* ESP32 -> Codec（播放） */
#define PIN_AUDIO_DIN       39   /* Codec -> ESP32（录音） */
#define PIN_I2C_SDA         48
#define PIN_I2C_SCL         47
#define AUDIO_IN_SAMPLE_RATE   24000
#define AUDIO_OUT_SAMPLE_RATE  24000
/* 注意：ES8389 的 7 位地址以数据手册为准（常见为 0x10）。
 * 0x20 已被 TCA9555 占用，两者共用 I2C_NUM_0，切勿写成同一地址。 */
#define ES8389_I2C_ADDR     0x10

/* ------------------------------------------------- IO 扩展器 TCA9555(XL9555) */
/* I2C 地址 0x20（A0/A1/A2 接地），16 位，P0.0~P1.7 */
#define TCA9555_I2C_ADDR    0x20
#define PIN_XL9555_INT      2

#define XIO_IO_SBU2         3
#define XIO_IO_SBU1         4
#define XIO_KEY_L           5    /* 左键（音量-） */
#define XIO_KEY_Q           6    /* 备用键 */
#define XIO_KEY_M           7    /* 中键（确认/对话） */
#define XIO_USB_SEL         8
#define XIO_SPK_EN          9    /* 功放使能，高有效 */
#define XIO_SYS_POW         10   /* 系统电源自锁，拉低=关机 */
#define XIO_VBUS_EN         11
#define XIO_EN_4G           12   /* WiFi 版无 4G 模组，保持高不影响 */
#define XIO_EN_3V3A         13
#define XIO_CHG_CTRL        14   /* 充电控制 / 关机时拉低 */
#define XIO_CHRG            15   /* 输入：0=USB 供电，1=电池供电 */

#define XIO_OUTPUT_MASK     0x3F18   /* 扩展器输出方向掩码 */
#define XIO_INPUT_MASK      0xC0E7   /* 扩展器输入方向掩码 */

/* ------------------------------------------------------------------ LCD */
/* ST7789，8 位 8080(i80) 并口，240×320 竖屏 */
#define PIN_LCD_CS          14
#define PIN_LCD_DC          12
#define PIN_LCD_RD          10   /* 屏只写，RD 拉高（配置为输出后置高） */
#define PIN_LCD_WR          11
#define PIN_LCD_D0          13
#define PIN_LCD_D1          9
#define PIN_LCD_D2          8
#define PIN_LCD_D3          7
#define PIN_LCD_D4          6
#define PIN_LCD_D5          5
#define PIN_LCD_D6          4
#define PIN_LCD_D7          3
#define PIN_LCD_BL          21   /* 背光 PWM，高亮度 */

#define LCD_H_RES           240
#define LCD_V_RES           320
#define LCD_PCLK_HZ         (20 * 1000 * 1000)
#define LCD_MIRROR_X        false
#define LCD_MIRROR_Y        false
#define LCD_SWAP_XY         false
#define LCD_INVERT_COLOR    true
#define LCD_OFFSET_X        0
#define LCD_OFFSET_Y        0

/* ----------------------------------------------------------------- 按键 */
#define PIN_KEY_R           0    /* 右键（音量+），GPIO0，低有效 */
#define KEY_ACTIVE_LOW_R    1
#define KEY_ACTIVE_LOW_L    0
#define KEY_ACTIVE_LOW_M    1

/* ----------------------------------------------------------------- 电池 */
/* 电池电压采样：GPIO1 = ADC1_CHANNEL_0；采样前需把 XIO_CHG_CTRL 拉低再拉回 */
#define PIN_BAT_ADC         1
#define BAT_ADC_UNIT        ADC_UNIT_1
#define BAT_ADC_CHANNEL     ADC_CHANNEL_0
#define BAT_ADC_ATTEN       ADC_ATTEN_DB_12

/* --------------------------------------------------------------- 板级常量 */
#define BOARD_NAME          "ATK-DNESP32S3-BOX2-WIFI"
#define BOARD_MODEL         "AIBOX2"
#define BOARD_LCD_NAME      "ST7789 240x320 i80"
#define BOARD_CODEC_NAME    "ES8389"

#endif /* BOARD_PINS_H */
