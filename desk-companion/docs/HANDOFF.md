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
   - **息屏时来通知自动亮屏**：设备息屏期间收到健康提醒 / AI 通知（`need_ok`、`done`、`error` 等，`idle`/`working` 除外）会临时亮屏显示，通知结束后自动回到息屏；主机再下发 `screen` 指令或按键唤醒后以主机/按键为准。`pc-agent` 在 PC 锁屏期间仍转发 AI 通知（健康提醒仍被屏蔽）。
7. **box 页面轮播（PC 端设置）**：`config.ini` 的 `[carousel]`（设置窗口「常规与健康设置」底部）。`pc-agent` 按间隔依次下发 `{"t":"open","id":"<page>"}`（固件原有指令，无需改固件），可选页面 `overview/clock/weather/monitor/timer/pet`，至少 2 页；PC 锁屏时不切页。
8. **疯狂工作宠物自动弹出（PC 端设置，默认关）**：`config.ini` 的 `[busy]`。
   - 采样：`RegisterRawInputDevices`（键盘 + 鼠标，`RIDEV_INPUTSINK`）只统计次数，不读取按键内容与鼠标位置；键盘计按下次数，鼠标计左/右/中键按下与滚轮，鼠标移动每 250ms 最多计 1 次（即最多 4 次/秒），合并为「键/秒」；开关关闭时不注册、不采样，与页面无关。
   - 判定：窗口 `window_sec` 内平均键速 ≥ `keys_per_sec`（默认 3 键/秒）或 CPU ≥ `cpu_pct`（默认 85，0=不使用）即弹出；回落到阈值 50%（CPU 为阈值-10）以下并持续 `exit_sec` 秒后收起，且至少显示 `min_show_sec` 秒，无冷却。
   - 显示：疯狂工作默认使用 `coding`（搬砖组），`hot` 为 CPU 过热组；设置可覆盖动画。下发 `{"t":"ai","state":"done","app":"Busy","style":"anim","anim":"coding","sticky":1}`，收起时下发 `state=idle`。
   - 优先级：健康提醒 / AI / 会议等任何通知都高于该宠物；`pc-agent` 记录通知占用时间，通知期间宠物让位，通知结束后若仍超标再重新弹出。PC 锁屏时不弹。
   - **动画映射核对（2026-12-14）**：agent 导入表与固件的 17 个类别基址一致，当前 `07_doubao` 包的 96 个动画文件齐全。已将疯狂工作默认及当前运行配置改为 `coding`，保留其它参数。
   - **映射修复已部署并刷写**：17 类分别维护轮换游标；通知选择组名时每 6 秒切换同组变体，指定编号则只播放该套。严格匹配完整编号，`coding_10`、`call_1junk` 等不再误认。缺省或未知动画按事件语义回退：`error → alert`、`need_ok → confirm`、其它 → success；明确指定且合法的动画优先。
   - agent 动画下拉框去除 `00_` 等两位数字前缀、去重并过滤不支持的文件名；固件也兼容此前保存的带前缀名称。
   - 验证：主机回归测试覆盖 17 个组、96 个编号动画、前缀和非法后缀、事件语义回退；agent/固件编译通过，COM7 烧录校验通过；设备收到回退/前缀测试及 14 秒 coding 组通知后未观察到 panic，结束后清除通知并恢复亮屏、重启 agent。实际动作画面仍需观察。
9. **PC 伴侣卡顿根因与止血（2026-12-14）**：
   - **根因（实测）**：空闲 CPU 仅 0.02%~0.04%，卡顿不在算力而在界面。设置窗口打开平均 **2970ms**，逐控件计时发现 Win32 原生 `COMBOBOX` 在本机每创建一个就要 60~220ms（按钮/输入框仅约 1~2ms），设置页有 12 个、测试窗口 3 个，合计约 2~3 秒。与字体、控件高度、填充条目数无关（换 4 种字体都约 180ms）。
   - **止血**：所有下拉框改为自绘按钮 + 弹出菜单（创建约 1ms，点击时才构建菜单），设置窗口打开 2970ms → 约 150ms。键鼠采样（Raw Input）移到独立线程 `input_thread_main`（`HWND_MESSAGE` 消息窗口），界面线程不再接收 `WM_INPUT`。
   - **模块拆分**（`main.cpp` 1902 → 987 行）：
     - `core_logic.h`：纯逻辑 `BusyDetector`（疯狂工作检测，含滞回/最短显示/通知让位）、`Carousel`（页面轮播）、`NotifyOccupancy`（通知占屏仲裁，通知 > 疯狂工作宠物 > 轮播），时间由调用者传入；`tests/core_tests.cpp` 用假时钟覆盖，`cmake --build build --target aibox-core-tests` 后运行 `build\aibox-core-tests.exe`。
     - `app_state.h`：界面模块访问的共享状态与辅助函数声明（定义在 `main.cpp`）；`push_cfg()` 统一「写 ini + 通知会议监听/键鼠采样线程」。
     - `ui_common.*`（主题跟随系统明暗色、DPI、字体、自绘开关/标签/下拉/按钮/导航项）、`settings_ui.cpp`（设置窗口）、`anim_picker.cpp`（缩略图动画选择器）、`tray_panel.cpp`（托盘快捷面板）。
   - **串口**：自动探测时优先尝试上次连通的口；连接失败按 300ms→2s 退避，`WM_DEVICECHANGE` 与暂停/退出通过 `g_wake_evt` 立即唤醒（暂停后恢复约 0.3~1.3s 重连）。
   - **新界面**：`res/app.manifest`（comctl v6 + PerMonitorV2 DPI）；设置窗口为侧栏 8 页（概览 / 提醒 / 会议 / 工作状态 / 页面轮播 / 宠物 / 通知测试 / 系统），页面按需创建，**改动即生效**（编辑框 350ms 防抖，开关与选择立即写入 `config.ini`，无「保存」按钮，关闭窗口时冲刷未落盘的编辑）；动画选择器按 17 个类别分组显示 GIF 首帧缩略图（后台线程用 GDI+ 读取）；托盘左键弹出快捷面板（暂停串口 / 页面轮播 / 疯狂工作宠物开关、打开设置、测试通知、退出），右键菜单精简为「状态 / 打开设置 / 暂停串口 / 退出」，双击打开设置。串口端口现在也写入 `[serial] port`。
   - **验证（最终版，2026-12-14）**：设置窗口打开 142~160ms、动画选择器 144ms、托盘面板 154ms；空闲 CPU 0.012%；30 轮开关设置窗口句柄 377→377 无增长；改键速阈值后 ini 即时更新；键鼠注入后「疯狂工作」从未触发→显示中→收起，行为与设计一致；暂停串口后恢复 348ms 重连；配置文件与测试前一致。
   - **内存说明**：打开设置窗口会让 Windows 载入中文字体 / 输入法等，工作集一次性增加约 45MB、系统句柄约 +240（反复打开不再增长，不是泄漏）。窗口关闭时 `trim_memory()` 压缩堆并释放工作集，空闲约 4.5~7.7MB；已提交私有内存约 38MB 与约 380~720 个系统句柄无法回收。此前文档里「常驻内存 <25MB、句柄 <300」的目标按工作集口径达成，句柄口径未达成。
   - 复测脚本在会话文件区：`ui_test2.ps1`（打开耗时 / 逐页截图 / 选择器 / 托盘面板 / 句柄浸泡）、`ui_func2.ps1`（改动即生效、键鼠检测、暂停恢复；注意会临时改键速阈值并还原为 6）、`ui_leak.ps1`（内存/句柄逐步对比）。
10. **会议到点提醒 / 喝水久坐不消失（2026-12-15）**：
   - **日历订阅**：Teams 没有本地接口可读日程，改为订阅 Outlook 网页版「发布日历」的 ICS 只读链接（设置 → 会议 → 日历订阅；`config.ini [calendar] enable / ics_url / lead_min`）。`calendar_watcher.cpp` 后台线程每 15 分钟 WinHTTP 拉取一次、每 15 秒检查；`calendar_ics.h` 是纯逻辑 ICS 解析（折行、UTC / TZID 时间、RRULE DAILY/WEEKLY(BYDAY)/MONTHLY/YEARLY + INTERVAL/COUNT/UNTIL、EXDATE、RECURRENCE-ID 覆盖，`aibox-core-tests` 覆盖）。到点发「会议已开始」，`lead_min>0` 时提前发「会议邀请」，样式沿用会议页设置。TZID 一律按本机时区处理。设置页有同步状态（含下一个会议）与「立即同步」。
   - **横幅识别**：Teams/飞书进程的小弹窗用 MSAA 读正文匹配「started the meeting」等（Chromium 无障碍树首次读取为空，会重读 4 次），尽力而为；以日历为准。
   - **喝水 / 久坐「不自动消失」**：`config.ini [health] water_sticky / sit_sticky`（默认 1），设置 → 提醒页开关；文字弹窗以 `dur=-1` 表示不超时（固件 `ui_show_health_alert` 支持），其他样式带 `sticky`。
   - **宠物包注意（2026-12-16）**：`/pet/append?dir=` 的路径不做 URL 解码，要用不转义的路径（如 `F:/a/b`）；只想更新几个槽位时，把对应 GIF 放进临时目录用 append 导入，不会清空旧包。09_fluent-3d-yellow 已把 7 个不贴切的槽位换成更合适的表情（coding_5 / hot_3 / call_4 / water_1 / build_3 / build_4 / message_3），原文件备份在 `_pack-work/fluent-3d/backup-09`。上次导入 09 时盒子掉线与包内容无关（重导 96 个文件全程稳定）；盒子被复位后这台电脑的 USB 口可能枚举失败（设备管理器显示 Unknown USB Device），拔插 USB 线即可恢复，不要用 RTS 脚本复位盒子。

---

## 4. 下一步接手任务（待推进）

- **阶段 2 & 3（方案已完整存档至 `desk-companion/docs/MEETING_LINKAGE.md`）**：
  - **Teams / 飞书会议联动 + 通用通知弹窗**：`pc-agent` 增加 `SetWinEventHook` + Core Audio 麦克风会话回调（0 轮询、零外部 DLL、免企业审批）与 `127.0.0.1:18080/notify`；设备端增加全局通知浮层弹窗、`ON AIR` 开会中状态及物理键一键静音 `MIC MUTED`。
- **阶段 4 — 开机静默自启 & 打包脚本**：
  - 一键写入当前用户 `shell:startup` 自启脚本（免 UAC）与公司便携 zip 打包脚本。
