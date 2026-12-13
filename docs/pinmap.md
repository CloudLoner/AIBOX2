# AIBOX 2（ATK-DNESP32S3-BOX2-WIFI）引脚表

来源：小智 AI 开源固件中该型号的板级配置（与出货固件一致）。
**改硬件只改 `components/board/include/board_pins.h`，其余文件不得硬编码引脚。**

## LCD — ST7789，8 位 8080(i80) 并口，240×320 竖屏

| 信号 | GPIO | 备注 |
|---|---|---|
| CS | 14 | |
| DC | 12 | cmd=0 / data=1（见 io 配置 dc_levels） |
| WR | 11 | 写时钟，20MHz |
| RD | 10 | 屏只写：配置为 INPUT_OUTPUT 后拉高 |
| D0..D7 | 13, 9, 8, 7, 6, 5, 4, 3 | 8 位并口数据 |
| BL | 21 | PWM 背光（LEDC 5kHz/10bit，0~100%） |
| RST | — | 与芯片复位共用，`reset_gpio_num = -1` |

关键参数：`invert_color(true)`、MADCTL 0x36=0x60、0x3A=0x55(RGB565)、queue_depth 7、dma_burst 64。

## 音频 — ES8389

| 信号 | GPIO |
|---|---|
| MCLK | 38 |
| BCLK | 40 |
| WS | 42 |
| DOUT (ESP→Codec) | 41 |
| DIN (Codec→ESP) | 39 |
| I2C SDA / SCL | 48 / 47（I2C_NUM_0，内部上拉） |
| 功放使能 | 扩展器 P9（XIO_SPK_EN，高有效） |

采样率 24kHz 双向。**I2C 地址待核（暂定 0x10；0x20 已被 TCA9555 占用）。**

## IO 扩展器 — TCA9555（丝印 XL9555），I2C 0x20，INT=GPIO2

| 位 | 用途 | 方向 | 上电值 |
|---|---|---|---|
| P3 | SBU2 | 输出 | 0 |
| P4 | SBU1 | 输出 | 0 |
| P5 | KEY_L（左键/音量-） | 输入 | — |
| P6 | KEY_Q（备用键） | 输入 | — |
| P7 | KEY_M（中键/确认） | 输入 | — |
| P8 | USB_SEL | 输出 | 1 |
| P9 | SPK_EN | 输出 | 1 |
| P10 | SYS_POW（系统自锁） | 输出 | 1，**拉低=关机** |
| P11 | VBUS_EN | 输出 | 0 |
| P12 | EN_4G | 输出 | 1（WiFi 版无模组） |
| P13 | EN_3V3A | 输出 | 1 |
| P14 | CHG_CTRL | 输出/输入 | 关机与电池采样时拉低 |
| P15 | CHRG（输入，0=USB，1=电池） | 输入 | — |

方向掩码：输出 `0x3F18`，输入 `0xC0E7`（与出厂固件一致）。
上电顺序：EN_3V3A → EN_4G → SPK_EN → USB_SEL → VBUS_EN(0) → SYS_POW。

## 按键

| 键 | 位置 | 有效电平 |
|---|---|---|
| 左（音量-） | 扩展器 P5 | 低 |
| 中（确认/对话） | 扩展器 P7 | 低 |
| 右（音量+） | GPIO0 | 低（内部上拉） |

## 电池

| 项 | 值 |
|---|---|
| 采样脚 | GPIO1 = ADC1_CH0 |
| 配置 | 12dB 衰减 / 12bit |
| 采样方法 | CHG_CTRL 拉低 → 延时 500ms → 连采 10 次取均值 → CHG_CTRL 切回输入 |
| 分档 | 2696→0% / 2724→20% / 2861→40% / 3038→60% / 3150→80% / 3280→100% |
| 低电阈值 | < 2630（约 3.4V）判低电 |

## 关机流程

背光置 0 → 停电量定时器 → CHG_CTRL 拉低 → SYS_POW 拉低。
USB 供电时 SYS_POW 断电无效（自锁由 VBUS 维持），`board_power_off()` 会返回 `ESP_ERR_NOT_SUPPORTED`。
