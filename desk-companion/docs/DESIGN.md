# AIBOX 工位桌搭伴侣（Desk Companion）详细设计文档 v2.0

> 适用硬件：ATK-DNESP32S3-BOX2-WIFI（ESP32-S3-R8 / 16MB Flash / 8MB PSRAM / ST7789 240×320 IPS / IMU `0x19`）
> 最后更新：2026-12-13

---

## 1. 系统总体架构

采用 **“纯 USB 串口直连 + PC 原生绿色伴侣代理”** 架构，彻底关闭设备端 Wi-Fi 射频以降低功耗与发热，并兼容公司 PC 代理、内网隔离及免管理员权限部署。

- **PC 伴侣（`desk-companion/dist/aibox-agent.exe`）**：C++20 Win32 纯静态单文件（1.04 MB，~3 MB 内存，0.0% CPU），系统托盘带定制蓝青圆角图标；采用视口感知按需采集（仅在 `monitor` 视图采集 CPU/MEM/NET）。
- **设备端（`firmware/base/`）**：直刷 `factory(0x20000)` 绕开 OTA 回滚误杀；PSRAM 实时生成 3 套 Apple 浅色弥散光壁纸；支持 `0x19` 三轴重力感应自动横竖屏旋转。

---

## 2. 硬件总线实测清单（I2C_NUM_0: SDA=48, SCL=47）

| 7 位 I2C 地址 | 器件 | 用途与实测说明 |
|---|---|---|
| `0x10` | **ES8389** | 音频 Codec（二期语音/提示音预留） |
| `0x19` | **三轴加速度计** | 兼容 SC7A20 / LIS3DH，PCB X/Y 轴与屏幕差 90°（`|ax|` 主导竖屏 `0°/180°`，`|ay|` 主导横屏 `ay>0?270:90`） |
| `0x20` | **TCA9555 (XL9555)** | IO 扩展器；按键极性：`L(P5)=低有效`，**`M(P7)=高有效`**，`R(GPIO0)=低有效` |

---

## 3. 界面切换状态机与三键交互规范（v2.1）

- **开机默认页**：`Home（综合页）`——带秒大时钟（`HH:MM:SS`）+ 简略天气小胶囊 + 仅 CPU/MEM 双环（无网速），可在 Settings 修改开机页。
- **时钟显示**：综合页和独立时钟页的数字及冒号使用固定占位，秒数变化不移动时分；横屏综合页及竖屏独立时钟页使用紧凑字号，避免数字在窄卡片中被裁切。
- **安卓 6 图标桌面（2×3 满格对称）**：`Home`、`Clock`、`Weather`、`Monitor`、`Timer`、`Settings`。
- **内容页内上下键直切**：`Home` ↔ `Clock` ↔ `Weather` ↔ `Monitor` ↔ `Timer` 无缝循环切换；长按中键 0.7s 返回图标桌面。
- **独立天气页（`Weather`）**：展示城市、当前温、天气状况、今日高低温 `H/L`、体感 `Feels`、湿度 `Humid`、风速 `Wind`（由 `pc-agent` 通过 Open-Meteo 单次请求一并下发）。
- **渲染图归档**：`assets/mockups/v2/`（`00_home_overview.jpg`、`01_launcher.jpg`、`02_clock.jpg`、`03_monitor.jpg`、`04_settings.jpg`、`05_weather.jpg`）。

```mermaid
flowchart TD
    BOOT["上电启动 (读 NVS: theme / bl / auto_rot / startup)"]
    BOOT -->|"startup = Launcher"| LAUNCHER["安卓图标主界面 (Launcher)"]
    BOOT -->|"startup = Clock"| CLOCK["1. Clock (超大时钟 + 小天气)"]

    LAUNCHER -->|"上键 L / 下键 R"| LAUNCHER
    LAUNCHER -->|"中键短按 M"| CLOCK
    LAUNCHER -->|"中键短按 M"| MONITOR
    LAUNCHER -->|"中键短按 M"| TIMER
    LAUNCHER -->|"中键短按 M"| SETTINGS
    LAUNCHER -->|"中键短按 M"| ABOUT

    subgraph APPS["内容应用态 (上/下键直接切换应用)"]
        CLOCK["1. Clock (超大时钟 + 小天气)"]
        MONITOR["2. Monitor (CPU/MEM 双环 + 网速)"]
        TIMER["3. Timer (专注番茄钟)"]
        ABOUT["4. About (设备信息)"]

        CLOCK <-->|"下键 R / 上键 L"| MONITOR
        MONITOR <-->|"下键 R / 上键 L"| TIMER
        TIMER <-->|"下键 R / 上键 L"| ABOUT
        ABOUT <-->|"下键 R / 上键 L"| CLOCK
    end

    SETTINGS["Settings (图形化设置列表)"]
    SETTINGS -->|"L/R 选行, M 改值存 NVS"| SETTINGS

    APPS -->|"中键长按 0.7s"| LAUNCHER
    SETTINGS -->|"中键长按 0.7s"| LAUNCHER
```

---

## 4. 逐页渲染图与详细规范

### 4.1 安卓图标主界面（`Launcher`）
![Launcher](../assets/mockups/v2/01_launcher.jpg)
- 横屏 2×3 / 竖屏 3×2 彩色渐变圆角图标网格：`Clock`、`Monitor`、`Timer`、`Settings`、`About`。
- L/R 键移动发光蓝框焦点，M 键短按打开。进入时上报 `view=launcher`，PC 伴侣停止采集。

### 4.2 超大时钟页（`Clock`）
![Clock](../assets/mockups/v2/02_clock.jpg)
- 72px 超大碳黑时钟占据视觉主角；右上精致小天气胶囊（`12° SH`）；下方下班倒计时小胶囊 + 4 颗页面指示点。
- **不显示任何网络速率或 CPU/MEM 信息**；上报 `view=clock`，PC 伴侣保持 0% 监控采集。

### 4.3 独立 PC 监控页（`Monitor`）
![Monitor](../assets/mockups/v2/03_monitor.jpg)
- 上方半透明玻璃卡片内含 88px Apple Watch 风格 CPU / MEM 双环；下方独立玻璃条显示 `DN` / `UP` 实时网速。
- 仅在 `view=monitor` 时 PC 伴侣启动 1s 轮询按变更推送。

### 4.4 图形化设置页（`Settings`）
![Settings](../assets/mockups/v2/04_settings.jpg)
- 现代浅色玻璃列表，L/R 移动高亮行，M 短按修改并写入 NVS，长按 M 返回桌面：
  1. `Theme`：`Sky Glass` / `Warm Dawn` / `Glacier Frost`（实时换肤）
  2. `Brightness`：`20%` / `45%` / `75%` / `100%`
  3. `Auto-Rotate`：`ON` / `OFF`（关闭时锁定当前方向）
  4. `Startup`：`Launcher` / `Clock`
  5. `USB Link`：只读显示连接状态

---

## 5. 双向串口协议（`@AIBOX:` NDJSON）
- 下行（PC → 设备）：`ping`、`time`、`sys`（仅 `view=monitor`）、`weather`、`rot`、`theme`、`shot`
- 上行（设备 → PC）：`pong`、`view`（`launcher`/`clock`/`monitor`/`timer`/`settings`/`about`）、`key`
- 截图协议：`@AIBOX_SHOT_BEGIN` / `@AIBOX_SHOT_ROW` / `@AIBOX_SHOT_END`（配合 `scripts/screenshot.py`）
