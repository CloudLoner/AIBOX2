# 屏幕显示异常排查记录（ATK-DNESP32S3-BOX2-WIFI / ST7789 8 位 i80）

## 1. 现象（用户现场复述）

- 上电后不是黑屏、也不是花屏；
- 「个别的文字好像是显出来了，其他的颜色就不对」；
- 无法拍照，只能描述。

归类：**像素数据通路是通的，字形轮廓正确，色调整体错误** ——典型的像素格式 / 字节序问题，而不是总线、时序或初始化失败。

## 2. 排查方法：与已知可用的同型号固件逐参数比对

本机无法访问 GitHub 直连，通过云主机拉取 `78/xiaozhi-esp32` 的
`main/boards/alientek/atk-dnesp32s3-box2-wifi/` 目录（该目录跑在同一块板子上，属已验证可用配置），
与本工程 `components/board/board_lcd.c`、`components/board/include/board_pins.h` 对照。

| 项目 | 参考固件 | 本工程（修复前） | 结论 |
|---|---|---|---|
| D0..D7 | 13, 9, 8, 7, 6, 5, 4, 3 | 同 | 一致 |
| DC / WR / CS / RD | 12 / 11 / 14 / 10 | 同 | 一致 |
| bus_width / pclk_hz | 8 / 20MHz | 同 | 一致 |
| max_transfer_bytes | 240*320*2 | 同 | 一致 |
| dma_burst_size | 64 | 同 | 一致 |
| dc_levels | idle=1, cmd=0, dummy=0, data=1 | 同 | 一致 |
| cs_active_high / pclk_active_neg / pclk_idle_low | 0 / 0 / 0 | 同 | 一致 |
| rgb_ele_order / bpp | RGB / 16 | 同 | 一致 |
| panel 初始化 | invert(true) → 21 条厂商寄存器（0x36=0x60、0x3A=0x55 …）→ swap_xy(false) → mirror(false,false) | 同（顺序也相同） | 一致 |
| **LVGL 像素字节序** | `lvgl_port_display_cfg.flags.swap_bytes = 1` | **未做交换** | **差异，根因** |
| **LVGL 刷新缓冲位置** | `buff_dma = 1`、`buff_spiram = 0`，宽度 20 行 | 放 PSRAM，40 行 | 差异，风险项 |

结论：硬件参数、寄存器序列、方向配置全部一致，唯一的功能性差异是 **RGB565 字节序**。
LVGL 9 按本机小端存放 RGB565（低字节在前），ST7789 走 8080 并口时按大端逐字节接收，
不交换就会出现「结构对、颜色错」——正是现场现象。

## 3. 本轮改动

1. `components/ui/ui.c` `flush_cb()`：送屏前对每个像素做
   `(v >> 8) | (v << 8)` 字节交换（等价于参考固件的 `swap_bytes = 1`）。
2. `display_port_init()`：LVGL 双缓冲从 PSRAM 改到 **内部 DMA 内存**
   （`MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL`），20 行 × 2 块 ≈ 19KB。
   i80（LCD_CAM）从 PSRAM 取数存在脏数据/撕裂风险，参考固件同样放在内部 RAM。
3. 新增开机彩条自检 `lcd_color_bars()`：红/绿/蓝/白/黑/灰 6 条色带，停留 2s 后进 UI。
   无需拍照即可判定：

   | 看到 | 说明 |
   |---|---|
   | 红绿蓝白黑灰，顺序正确 | 已正常 |
   | 颜色发暗黄/青色怪色，条带边界清楚 | 仍是字节序问题 |
   | 红、蓝两条互换 | RGB/BGR 顺序错（改 `LCD_RGB_ELEMENT_ORDER_BGR`） |
   | 白变黑、黑变白 | 反色错（改 `LCD_INVERT_COLOR false`） |

## 4. 仍未解决

- 上电约 1s 起 USB 掉线重连约 20s（host 报 `ClearCommError`），该窗口内 `board_lcd` / `ui` 日志全部丢失，
  因此**屏初始化的运行期日志拿不到**，本次结论完全基于静态比对。
  已排除「控制台配置」与「上电时序延时」两个方向，尚未做 IO 扩展器逐位二分。
- ES8389 7 位 I2C 地址待核（代码暂定 0x10）。
