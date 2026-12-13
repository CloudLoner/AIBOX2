# AIBOX 2（ATK-DNESP32S3-BOX2-WIFI）

ESP32-S3 基座固件与恢复固件工作区，所有开发依赖（ESP-IDF v5.5、工具链、离线子模块包、Wi-Fi 配置文件）均自包含在本目录内。

## 目录结构

```text
AIBOX/
├── deps/                  # 开发依赖（完全自包含）
│   ├── esp-idf/           # ESP-IDF v5.5 源码
│   ├── espressif/         # ESP32-S3 工具链与 Python 虚拟环境 (IDF_TOOLS_PATH)
│   └── offline-tarballs/  # 离线子模块源码包缓存
├── firmware/              # 固件源码
│   ├── base/              # 主基座固件（LVGL 9 + Wi-Fi + OTA + 应用运行时）
│   └── recovery/          # factory 恢复固件（热点网页救援刷机 + 启动交接）
├── desk-companion/        # 工位桌搭伴侣（PC 端联动服务 + 设备端应用开发）
├── scripts/               # 构建、烧录、配网、串口抓日志脚本
│   ├── env.ps1            # 统一 ESP-IDF 环境入口（dot-source 使用）
│   ├── build.ps1          # 一键构建主固件 / 恢复固件
│   ├── flash_all.ps1      # 一键全量刷写（bootloader + 分区表 + recovery + base）
│   ├── provision.ps1      # 自动连接热点配网并恢复本机 Wi-Fi
│   ├── test_rescue_upload.ps1 # 恢复固件网页刷机测试
│   ├── capture_all.py     # 串口日志抓取
│   ├── capture_wifi.py    # 串口 Wi-Fi/OTA 关键日志过滤
│   └── wlan-profiles/     # Windows WLAN 配置文件（AP / Recovery）
├── releases/              # 发布镜像与 OTA 素材
│   ├── full/              # 合并全量烧录镜像
│   └── ota/               # OTA 差分/版本镜像与 manifest.json
├── docs/                  # 项目文档、计划、引脚图、构建与验证记录
└── vendor/                # 原厂参考资料（正点原子 A 盘）
```

## 快速开始

所有命令均在仓库根目录 `D:\Workspace\AIBOX` 下执行：

```powershell
# 1. 进入 ESP-IDF 命令行环境
. .\scripts\env.ps1

# 2. 一键构建主固件（或 -Target recovery / -Target all）
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target all

# 3. 一键全量刷写（构建并烧录 bootloader + 分区表 + recovery + base）
powershell -ExecutionPolicy Bypass -File scripts\flash_all.ps1 -Port COM3

# 4. 串口日志抓取
python scripts\capture_all.py 60
```

更多说明见：
- 主固件架构与刷写指南：[firmware/base/README.md](firmware/base/README.md)
- 构建环境与排坑记录：[docs/build-env.md](docs/build-env.md)
- Wi-Fi OTA 与恢复链验证记录：[docs/OTA-验证记录.md](docs/OTA-验证记录.md)
- 硬件引脚映射：[docs/pinmap.md](docs/pinmap.md)
