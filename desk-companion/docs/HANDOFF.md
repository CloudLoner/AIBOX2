# AIBOX 工位桌搭伴侣（Desk Companion）交接文档（Handoff）

> 更新时间：2026-12-13
> 当前里程碑：**阶段 0 ~ 2E（v2.9：Apple 全中文 7 应用 + 独立返回键 + 锁屏息屏 + 健康节奏 + AI 编程副屏 + 三大类联动通知 `card`/`flash`/`anim` + 11MB 高速 FATFS 存储 + 6,910 字形全量 GB2312 中文字库 + 多套 `pet-packs/` 动态多帧 GIF 宠物包）已完成并真机验收**

---

## 1. 当前交付产物与关键路径

| 模块 | 路径 | 说明 |
|---|---|---|
| PC 绿色便携发布包 | `desk-companion/dist/` | 直接拷贝到公司 PC 双击运行（`aibox-agent.exe` + `config.ini` + `notify.bat` + `pet-packs/` + `fonts/`，约 1.2 MB 零外部 DLL，专用内存 ~3.4 MB，CPU 0%） |
| PC 伴侣源码 | `desk-companion/pc-agent/` | `src/`（C++20 Win32）+ `res/app.ico`（定制 Apple 蓝青圆角图标） |
| 设备端主固件源码 | `firmware/base/` | `main.c`、`components/desk_link/`、`components/board/board_imu.c`、`components/ui/` |
| 串口截图脚本 | `scripts/screenshot.py` | 零 Pillow 依赖，串口抓取真实屏幕保存为 PNG |
| 一键构建脚本 | `scripts/build.ps1` | 自动加载 `deps/esp-idf` 与 `deps/espressif` |
| 设计 / 计划 / 视觉资产 | `desk-companion/docs/`、`desk-companion/assets/` | 协议规范、进度表、概念图与真机实拍截图 |

---

## 2. 日常开发与部署常用命令

### 2.1 编译 PC 伴侣（绿色单文件）
```powershell
Stop-Process -Name "aibox-agent" -ErrorAction SilentlyContinue
cmake -S desk-companion\pc-agent -B desk-companion\pc-agent\build -G "MinGW Makefiles"
cmake --build desk-companion\pc-agent\build -j
```
> **带去公司 PC 部署**：直接拷贝 `desk-companion\pc-agent\build\aibox-agent.exe` 和 `config.ini` 两个文件即可双击运行（零安装、零管理员权限；公司断外网时把 `config.ini` 中 `offline_mode=1`）。

### 2.2 编译并刷写设备端固件（直刷 `factory @ 0x20000`）
> **刷机前务必先右键托盘勾选 `Pause Serial (Flash Mode)` 或关闭 `aibox-agent.exe` 释放 COM 口！**
```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target base
$py = "deps\espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe"
& $py -m esptool --chip esp32s3 -p COM3 -b 460800 write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x20000 firmware\base\build\aibox2_base.bin
```

### 2.3 串口截图自检（无需相机拍屏）
```powershell
# 需先暂停或关闭 aibox-agent.exe 释放 COM3
deps\espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe scripts\screenshot.py COM3 desk-companion\screenshot.png
```

---

## 3. 已踩过的关键坑与避坑清单（接手必看）

1. **为什么直接刷 `factory(0x20000)` 而非 `ota_0(0x160000)`**：
   - 原三层 OTA 方案开启了 20 秒 `PENDING_VERIFY` 回滚保护；USB-Serial/JTAG 在 Windows 打开 COM 口瞬间若产生 RTS 脉冲复位，会导致 bootloader 误判自检失败把 `ota_0` 标成 `ABORTED` 并永久回滚到不点屏的 `factory` 恢复固件。
   - 关闭 Wi-Fi 射频后主固件仅 ~730 KB（`factory` 分区 1.25 MB 剩余 43%），直接烧入 `factory(0x20000)` 并清 `otadata(0xF000)`，上电 0 秒直进主屏，彻底杜绝误回滚黑屏。
2. **中键硬件极性反转**：
   - 经原厂 `atk_dnesp32s3_box2.cc` 核实：`XIO_KEY_L`（P5）与 `GPIO0`（右键）为低电平有效（按下=0），但 **`XIO_KEY_M`（P7 中键）为高电平有效（按下=1）**。已在 `board.c` 修正。
3. **屏幕原生尺寸与字节序**：
   - ST7789 默认方向为 **240×320 竖屏**；LVGL 9 内部小端 RGB565 送 8080 并口前必须在 `flush_cb` 做高低字节交换（PSRAM 截图镜像缓冲必须在交换**前**拷贝，否则截图偏色）。
4. **16 MB Flash 分区与全量中文字库**：
   - `partitions.csv` 保留原 `nvs(0x9000, 24KB)` 不动，合并 `factory` 为 **4.875 MB**（79% 空闲），挂载 **11 MB 高速 FATFS + 磨损均衡 `/storage`**。
   - `/storage/cn14.bin`（762 KB）与 `/storage/cn16.bin`（1037 KB）包含全部 **6,763 个 GB2312 简体汉字 + 标点（共 6,910 字形）**，开机自动载入 8 MB PSRAM（LVGL 9 A8 渲染，可通过 `scripts/upload_cn_fonts.py COM3` 重传）。
   - 多帧宠物动图与专属通知动图（`p00.apf`..`p63.apf`）经 PSRAM 完整缓冲校验后落盘 `/storage`，杜绝掉包花屏；只要导入了自定义包就会排他轮播自定义包，绝不串入内置猫。
5. **实测 I2C 地址**：
   - 总线实测挂载 3 颗芯片：`0x10`（ES8389 音频）、`0x19`（三轴重力传感器）、`0x20`（TCA9555 扩展器）。
6. **Windows 锁屏联动协议**：
   - `aibox-agent.exe` 使用隐藏顶层窗口注册 `WTSRegisterSessionNotification`，监听 `WTS_SESSION_LOCK` / `PBT_APMSUSPEND` 下发 `@AIBOX:{"t":"screen","on":0}`（同时暂停系统指标采集），监听 `WTS_SESSION_UNLOCK` 下发 `@AIBOX:{"t":"screen","on":1}` 并立即同步时间。
   - 设备端熄屏时同时关闭背光 PWM（0%）与 ST7789 显示输出（`esp_lcd_panel_disp_on_off(false)`），解锁或按设备任意键即可恢复原亮度并亮屏。

---

## 4. 下一步接手任务（待推进）

- **阶段 2 & 3（方案已完整存档至 `desk-companion/docs/MEETING_LINKAGE.md`）**：
  - **Teams / 飞书会议联动 + 通用通知弹窗**：`pc-agent` 增加 `SetWinEventHook` + Core Audio 麦克风会话回调（0 轮询、零外部 DLL、免企业审批）与 `127.0.0.1:18080/notify`；设备端增加全局通知浮层弹窗、`ON AIR` 开会中状态及物理键一键静音 `MIC MUTED`。
- **阶段 4 — 开机静默自启 & 打包脚本**：
  - 一键写入当前用户 `shell:startup` 自启脚本（免 UAC）与公司便携 zip 打包脚本。
