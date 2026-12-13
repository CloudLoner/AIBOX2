# Teams / 飞书会议联动与通知提醒方案（阶段 2B 已实现上线）

> 更新日期：2026-12-13（已落地至 `pc-agent/src/meeting_watcher.h/.cpp`，实测伴侣私密内存 **3.34 MB**，零外部 DLL，免 IT 审批）
> 适用范围：AIBOX Desk Companion（`pc-agent` + `firmware/base`）  
> 约束红线：**零企业 IT 审批、零管理员权限（免 UAC）、绿色单文件便携、~3 MB 专用内存、0% 轮询 CPU**

---

## 一、目标场景

1. **收到会议提醒 / 语音视频来电弹窗**
   - 桌面版 **Microsoft Teams**（`ms-teams.exe` / `Teams.exe`）与 **飞书**（`Feishu.exe` / `Lark.exe`）弹出来电或日程会议提醒时，AIBOX 立即弹出高辨识度通知卡片（支持唤醒暗屏、短按中键消除或超时自动消退）。
2. **进入会议自动显示「开会中（ON AIR / IN MEETING）」**
   - 当 Teams 或飞书实际占用系统麦克风进入通话/会议时，AIBOX 自动进入/显示醒目的「开会中」状态提示，方便工位同事一眼识别；散会释放麦克风后自动恢复原界面。
3. **（可选）会议中物理键一键静音麦克风**
   - 开会状态下按 AIBOX 物理键直接切换系统/会议麦克风静音，并在屏幕上同步高亮显示 `MIC MUTED`。
4. **复用通用本机通知接口（阶段 2 合一）**
   - 与 `http://127.0.0.1:18080/notify` 复用同一套设备端弹窗协议与 UI，后续编译完成、脚本跑完等事件也能直接触发弹窗。

---

## 二、Windows 端技术方案（纯原生事件驱动，零轮询）

### 为什么不用云端 API / WinRT `UserNotificationListener`？
- **云端 Graph API / 飞书开放平台机器人**：在公司电脑通常需要企业管理员审批 OAuth 权限，且受公司内网限制。
- **WinRT `UserNotificationListener`**：在 Windows 10/11 上强制要求 MSIX 打包身份（AppIdentity），会破坏当前「绿色单文件 `.exe` 拷贝即用」的便携架构。

### 采用的原生 Win32 组合方案

| 能力 | Windows 原生 API | 资源开销 | 触发机制 |
|---|---|---|---|
| **来电 / 日程弹窗捕获** | `SetWinEventHook`（`EVENT_OBJECT_SHOW` / `EVENT_OBJECT_NAMECHANGE`）+ COM `IUIAutomation`（`UIA_Window_WindowOpenedEventId`） | 0% CPU（纯事件回调） | 过滤进程名 `ms-teams.exe`、`Teams.exe`、`Feishu.exe`、`Lark.exe` 及 Windows Toast 宿主窗口，匹配来电/会议/日程提醒标题关键词 |
| **开会中状态检测** | Core Audio `IAudioSessionManager2` + `IAudioSessionNotification` + `IAudioSessionEvents` | 0% CPU（系统回调） | 监听捕获设备（麦克风）上属于 Teams/飞书的音频会话进入 `AudioSessionStateActive`（进会）与 `Inactive/Expired`（散会） |
| **一键麦克风静音** | Core Audio `IAudioEndpointVolume::SetMute` + `IAudioEndpointVolumeCallback` | 0% CPU（系统回调） | 双向同步物理按键静音操作与系统静音状态变化 |

> **依赖检查**：仅新增 Windows 自带系统库 `ole32.dll` / `oleaut32.dll` / `oleacc.dll`，依旧 **零外部 DLL**，无需安装任何运行库。

---

## 三、串口协议扩展（`@AIBOX:<json>\n`）

### 1. PC → AIBOX：通知弹窗帧
```json
@AIBOX:{"t":"notify","src":"teams","kind":"call","title":"Weekly Sync","sub":"Incoming Call","ttl":15}
```
- `src`：来源标识（`teams` / `feishu` / `system` / `task`）
- `kind`：类型（`call` 来电 / `meeting` 会议提醒 / `ok` 完成 / `err` 告警 / `info` 普通）
- `title` / `sub`：ASCII 简短标题与副标题（中文标题在 PC 端按映射或转写为简短英文标签，如 `Feishu Call` / `Feishu Meeting` / `Teams Call`，避免设备端缺字方块）
- `ttl`：自动消退秒数（`0` 表示需手动按键确认）

### 2. PC → AIBOX：会议中状态帧
```json
@AIBOX:{"t":"meeting","active":1,"src":"feishu","muted":0}
```
- `active`：`1`=进入会议，`0`=结束会议
- `src`：`teams` / `feishu` / `other`
- `muted`：`1`=麦克风已静音，`0`=麦克风开启

### 3. AIBOX → PC：按键控制帧（复用现有协议扩展）
```json
@AIBOX:{"t":"cmd","op":"toggle_mic"}
```

---

## 四、设备端 UI 与交互设计（Apple 浅色毛玻璃风格）

1. **通知浮层卡片（Overlay Toast / Modal）**
   - 顶部或居中弹出白色毛玻璃圆角卡片 + 左侧彩色状态条：
     - `Teams`：靛蓝紫（`#5B5FC7`）
     - `Feishu`：青蓝色（`#00D6B9` / `#3370FF`）
     - `Error`：珊瑚红（`#FF3B30`）
   - 若设备处于非锁屏暗屏状态，可短暂唤醒提示；短按中键（M）立即关闭浮层。
2. **开会中状态页（ON AIR Card）**
   - 会议开始时可自动切换或顶部显示醒目胶囊：`ON AIR · TEAMS` / `ON AIR · FEISHU`。
   - 若开启静音联动：按中键切换静音，页面切换为高对比红色 `MIC MUTED` 提示，再次短按恢复 `MIC LIVE`。
   - 会议结束自动恢复到进会前的页面（如 `Overview`）。

---

## 五、后续实施清单（Checklist）

- [ ] **PC 伴侣**：新增 `src/meeting_watcher.h/.cpp`（`SetWinEventHook` + Core Audio 麦克风会话回调 + 防抖去重）
- [ ] **PC 伴侣**：`config.ini` 增加 `[meeting]` 配置段（`enable=1`、`auto_on_air=1`、`mic_mute_key=1`）
- [ ] **PC 伴侣**：可选同步接入 `127.0.0.1:18080/notify` 复用 `notify` 帧
- [ ] **设备固件**：`desk_link.c` 解析 `notify` 与 `meeting` 帧
- [ ] **设备固件**：`ui.c` / `ui_apps.c` 实现全局通知浮层卡、`ON AIR` 会议状态与静音按键回传
- [ ] **实机验收**：真实 Teams / 飞书来电与进会测试 + 串口截图验证 + 内存/CPU 复测（保持 <5 MB / 0% CPU）
