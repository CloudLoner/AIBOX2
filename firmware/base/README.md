# AIBOX 2 基座固件（ATK-DNESP32S3-BOX2-WIFI）

ESP-IDF 5.5 + LVGL 9 的**平台层固件**：硬件驱动、Wi-Fi、界面框架、A/B 升级与回滚保护。
业务功能（语音/音乐/时钟/小工具）以应用包形式挂在框架上，不写进基座。

## 目录结构

```
firmware/
├── components/
│   ├── board/        引脚定义 + LCD(i80 ST7789) + I2C/扩展器 + 背光 + 按键 + 电池/关机
│   ├── sys_core/     事件总线（订阅/派发任务）+ NVS 配置中心
│   ├── net_svc/      Wi-Fi STA 重连退避 + 网页配网门户 + SNTP 对时
│   ├── ota_svc/      manifest 比对 + esp_https_ota + PENDING_VERIFY 回滚自检
│   ├── app_runtime/  应用注册表 / 生命周期 / 按键分发
│   └── ui/           LVGL 9 移植 + 状态栏 + 启动器 + 内置应用
├── main/             启动顺序：NVS→板级→应用注册→UI→网络→OTA 自检
├── partitions.csv    16MB / OTA A-B / littlefs
└── sdkconfig.defaults
```

## 构建

```powershell
# 前置：ESP-IDF v5.5 + esp32s3 工具链已自包含在仓库根目录 deps/
# 在仓库根目录（D:\Workspace\AIBOX）执行：
. .\scripts\env.ps1

cd firmware\base
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

一键构建（等效，在仓库根目录执行）：`powershell -ExecutionPolicy Bypass -File scripts\build.ps1`（加 `-Flash -Port COM7` 可直接烧写）。

**本机构建结果（已验证）**：`idf.py build` 完整通过，产出

| 产物 | 大小 |
|---|---|
| `build/aibox2_base.bin`（应用） | 1,341,872 B（分区占用 35%，剩 65%） |
| `build/bootloader/bootloader.bin` | 21,184 B |
| `build/partition_table/partition-table.bin` | 3,072 B |
| `build/ota_data_initial.bin` | 8,192 B |

依赖策略：**零组件管理器**（`main/idf_component.yml` 只声明 `idf >= 5.3`）。LVGL 9.2.2 以本地组件形式内置于 `components/lvgl/`；IO 扩展器为自写 `board_ioex.c`（不经 `esp_io_expander`）；按键为自写 20ms 轮询消抖。构建环境里踩过的坑与修复见 `..\..\docs\build-env.md`。

## 刷写（三种方式）

烧写参数已固化为：chip `esp32s3`、flash_mode `dio`、flash_size `16MB`、flash_freq `80m`，四个分片偏移 `0x0` / `0x8000` / `0xf000` / `0x20000`（见 `build/flasher_args.json`）。

**0. 先确认串口**：板子用 USB-C 连接，Windows 出现新的 `COMx`（CH343 / CP210x 驱动需已装）。当前机器只枚举到 `COM1`，说明板子没插或驱动没装。

**1. 推荐：IDF 直接烧（分片烧，带校验）**

```powershell
# 在仓库根目录执行
. .\scripts\env.ps1
cd firmware\base
idf.py -p COM7 flash        # 会自动按 flasher_args.json 烧 bootloader/分区表/otadata/app
idf.py -p COM7 monitor      # 看启动日志
```

或用一键脚本（构建 + 烧写 + 监视）：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Flash -Port COM7 -Monitor
```

**2. 单文件烧写（不用 IDF，只要 esptool）**

已生成合并镜像 `releases\full\aibox2_base_full.bin`（1,472,944 B，含 bootloader + 分区表 + otadata + app，烧到 `0x0`）：

```powershell
python -m esptool --chip esp32s3 -p COM7 -b 460800 write_flash 0x0 releases\full\aibox2_base_full.bin
```

**3. 全片擦除后再烧（怀疑旧固件/NVS 残留时）**

```powershell
python -m esptool --chip esp32s3 -p COM7 erase_flash
python -m esptool --chip esp32s3 -p COM7 -b 460800 write_flash 0x0 releases\full\aibox2_base_full.bin
```

**进下载模式的两种情况**：ESP32-S3 一般不用手动进 boot，`esptool` 会自动复位；若一直 `Failed to connect`，按住板上的 BOOT（即中键/GPIO0 那颗）再插 USB，或按住 BOOT 后短按 RST。

**刷之前先记录原厂固件**（想回滚到小智原版的话）：

```powershell
python -m esptool --chip esp32s3 -p COM7 -b 460800 read_flash 0 0x1000000 factory_backup.bin
python -m esptool --chip esp32s3 -p COM7 read_flash 0 0x40 flash_id_info.bin   # 顺带确认真实容量
```

`read_flash 0 0x40` 那一步只为看 `Detected flash size`：如果打出来是 `8MB`，必须先改 `partitions.csv` / `sdkconfig.defaults` 再烧，否则 16MB 布局里 `storage` 分区落在 Flash 之外。

## 出厂验证顺序（上真机先做这 4 步）

1. `idf.py -p COMx flash monitor` → 串口出现 `ATK-DNESP32S3-BOX2-WIFI ready (backlight 60%, usb power)`
2. 屏幕点亮 → 状态栏有 `WiFi --` / `--:--` / `100%`，下方 5 个图标格
3. 右键（GPIO0）→ 焦点右移；中键 → 进入 Settings
4. 手机连 `AIBOX2-XXXX` 热点 → 打开 192.168.4.1 → 填 Wi-Fi → 设备重启联网

## 已知未完成 / 必须实测的点

| 项 | 状态 |
|---|---|
| **ES8389 音频** | 未实现。地址 `ES8389_I2C_ADDR 0x10` 是推定值（0x20 被 TCA9555 占用），须以数据手册/正点原子例程核对；寄存器初始化表同样缺失 |
| **16MB Flash** | 按 16MB 规划分区；先跑 `esptool flash_id` 确认，若是 8MB 需改 `partitions.csv` 与 `sdkconfig.defaults` |
| **编译** | ✅ 已完整通过 `idf.py build`（app + bootloader + 分区表），产物见上表；真机未烧写过 |
| **`abx` 应用包管理器** | 未实现。当前只有内置应用；Tier B 热插拔包（zip：manifest.json + lvgl UI 描述 + 资源）是下一阶段 |
| **中文 UI** | 当前用 LVGL 内置 Montserrat（仅 ASCII）。要显示中文需启用 `lv_font_source_han_sans` 或自制字库 |
| **OTA 服务器** | `ota_svc` 需要 NVS 里 `ota/manifest_url` 才有内容可升；格式见下 |

## OTA manifest 格式

```json
{
  "base": { "version": "0.2.0", "url": "https://example.com/aibox2_base_0.2.0.bin",
            "sha256": "..." },
  "apps": { "index_url": "https://example.com/apps/index.json" }
}
```

版本号按点分段数字比较，只有远端更高才下载；写入 `ota_1` 后重启，新固件 20s 自检通过才 `mark_app_valid`，否则自动回滚。

## 按键约定

| 键 | 启动器 | 应用内 |
|---|---|---|
| 左（P5） | 焦点左移 | 视应用而定（Settings：背光 -10%） |
| 右（GPIO0） | 焦点右移 | Settings：背光 +10% |
| 中（P7） | 进入应用 | Settings：检查更新；其它应用：返回启动器 |
