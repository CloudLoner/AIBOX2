# AIBOX AI 编程副屏部署指南（GitHub Copilot & Claude Code）

> **本文档既可供人工阅读，也可直接喂给另一台电脑上的 GitHub Copilot / Claude Code / Antigravity，让 AI 自动为你完成全部配置。**

---

## 一、工作原理与前置条件

1. 把便携目录 `desk-companion/dist/` 里的 **`aibox-agent.exe`** 和 **`config.ini`** 拷贝到目标 Windows 电脑任意目录，双击运行 `aibox-agent.exe`（免安装、免管理员权限、零外部 DLL）。
2. `aibox-agent.exe` 启动后会自动连接 USB 口上的 AIBOX，并在本机监听 **`http://127.0.0.1:18080`**（仅本机回环访问，不触网、不弹防火墙）。
3. **接口规范**：`POST http://127.0.0.1:18080/ai`（同时兼容 `/notify`）
   - 支持**简明 JSON**：`{"state":"working|need_ok|done|error|idle","app":"Copilot|Claude","title":"可选标题","sub":"可选副标题"}`
   - 也支持**直接透传 Claude Code / GitHub Copilot 原生 stdin Hook JSON**（伴侣会自动识别 `hook_event_name`、`tool_name`、`message` 并映射为对应状态）：
     - `PreToolUse` / `preToolUse` / `UserPromptSubmit` → `working`（AIBOX 顶部显示灵动岛胶囊「Copilot/Claude 工作中」，不遮挡主屏）
     - `Notification` / `PermissionRequest` → `need_ok`（AIBOX 弹出暖橙色卡片「等你确认」）
     - `Stop` / `stop` / `agentStop` → `done`（AIBOX 弹出翡翠绿卡片「任务完成」）

---

## 二、方案 A：配置 VS Code 中的 GitHub Copilot（Agent 模式）

> 适用：VS Code + GitHub Copilot（支持 `.github/hooks/*.json`）。

### 执行步骤（供 AI 或人工执行）
在目标项目根目录创建文件 **`.github/hooks/aibox.json`**（如 `.github/hooks/` 目录不存在则先创建），写入以下内容：

```json
{
  "version": 1,
  "hooks": {
    "preToolUse": [
      {
        "type": "command",
        "windows": "curl.exe -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Copilot\" -H \"Content-Type: application/json\" --data-binary @-",
        "command": "curl -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Copilot\" -H \"Content-Type: application/json\" --data-binary @-",
        "timeout": 5
      }
    ],
    "stop": [
      {
        "type": "command",
        "windows": "curl.exe -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Copilot&state=done&style=anim&anim=success&color=green\" -H \"Content-Type: application/json\" --data-binary @-",
        "command": "curl -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Copilot&state=done&style=anim&anim=success&color=green\" -H \"Content-Type: application/json\" --data-binary @-",
        "timeout": 5
      }
    ]
  }
}
```

> 若想在所有仓库全局生效，可在 VS Code 命令面板打开 **Agent Customizations / Hooks**，将上述 `preToolUse` 和 `stop` 两条命令添加到用户级 Hook 中。

### 当前项目已部署配置（2026-12-14）

已改为用户级全局配置，文件位于 `%USERPROFILE%\.copilot\hooks\aibox.json`（不在仓库内，对所有项目生效）：使用 Copilot 支持的事件别名 `UserPromptSubmit`、`PreToolUse`、`Stop`，分别推送工作中、工作中、完成状态。URL 显式指定 `state`，不依赖不同客户端的 stdin 字段格式。

部署时请对上方简化模板的命令作以下调整（Claude 模板同样适用）：

- 将 `--data-binary @-` 写成 JSON 字符串内的 `--data-binary \"@-\"`，避免 PowerShell 把裸 `@-` 解析为非法语法。
- 添加 `--noproxy \"*\"`，确保本机通知不经过环境代理。
- Windows 添加 `-o NUL`，Linux/macOS 添加 `-o /dev/null`，丢弃 HTTP 响应，避免 `{"ok":true}` 被当作 Hook 控制输出。
- 保留 curl 的 1 秒超时和 Hook 的 5 秒超时。
- **命令末尾追加 `; exit 0`**（Copilot 与 Claude 的所有 Hook 命令均适用，PowerShell / bash 通用）：`aibox-agent.exe` 未运行时 curl 会返回非零退出码（连接被拒为 7），客户端会显示 Hook 警告；追加后 Hook 始终返回成功。上方简化模板为便于阅读未带此后缀，部署时请补上。
- 用户级 Copilot 配置示例（`windows` 字段给 Windows，`command` 字段给 Linux/macOS）：

```json
{
  "version": 1,
  "hooks": {
    "Stop": [
      {
        "type": "command",
        "windows": "curl.exe --noproxy \"*\" -s -m 1 -o NUL -X POST \"http://127.0.0.1:18080/ai?app=Copilot&state=done&style=anim&anim=success&color=green&dur=15\" -H \"Content-Type: application/json\" --data-binary \"@-\"; exit 0",
        "command": "curl --noproxy \"*\" -s -m 1 -o /dev/null -X POST \"http://127.0.0.1:18080/ai?app=Copilot&state=done&style=anim&anim=success&color=green&dur=15\" -H \"Content-Type: application/json\" --data-binary @- ; exit 0",
        "timeout": 5
      }
    ]
  }
}
```

**2026-12-14 验证（agent 未运行）**：`aibox-agent.exe` 未运行、18080 不可达时，Copilot 的 3 个事件（UserPromptSubmit / PreToolUse / Stop）与 Claude 的 5 个事件（UserPromptSubmit / PreToolUse / PermissionRequest / Notification / Stop）的实际命令退出码均为 0；去掉 `; exit 0` 后退出码为 1。

配置写入后，重新开启 Copilot 会话；若未发现 Hook，可重新加载 VS Code 窗口并在 Agent Customizations / Hooks 中检查。

---

## 三、方案 B：配置 Claude Code（全局生效）

> 适用：Windows / macOS / Linux 上的 Claude Code CLI 或 VS Code 扩展。

### 执行步骤（供 AI 或人工执行）
1. 定位用户级配置文件：
   - Windows：`%USERPROFILE%\.claude\settings.json`（即 `C:\Users\<用户名>\.claude\settings.json`）
   - macOS / Linux：`~/.claude/settings.json`
2. 如果文件已存在，**务必保留原有配置键**，只合并/新增 `"hooks"` 字段（不要覆盖原有 `permissions`、`env` 等配置）；若不存在则新建该 JSON 文件：

```json
{
  "hooks": {
    "PreToolUse": [
      {
        "matcher": "",
        "hooks": [
          {
            "type": "command",
            "command": "curl.exe -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Claude\" -H \"Content-Type: application/json\" --data-binary @-",
            "timeout": 5
          }
        ]
      }
    ],
    "Notification": [
      {
        "matcher": "",
        "hooks": [
          {
            "type": "command",
            "command": "curl.exe -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Claude&state=need_ok&style=anim&anim=confirm&color=orange&sticky=1\" -H \"Content-Type: application/json\" --data-binary @-",
            "timeout": 5
          }
        ]
      }
    ],
    "Stop": [
      {
        "matcher": "",
        "hooks": [
          {
            "type": "command",
            "command": "curl.exe -s -m 1 -X POST \"http://127.0.0.1:18080/ai?app=Claude&state=done&style=anim&anim=success&color=orange\" -H \"Content-Type: application/json\" --data-binary @-",
            "timeout": 5
          }
        ]
      }
    ]
  }
}
```

> 说明：Windows 10/11 系统自带 `curl.exe`；命令限制为 1 秒网络超时。所有 Hook 命令末尾均追加 `; exit 0`（Claude 模板同理，部署时请补上；本机已配置），因此伴侣未启动时 Hook 也返回成功，不产生警告；通知失败不应作为审批依据。

本机部署额外配置了 `UserPromptSubmit`（立即显示工作中）与 `PermissionRequest`（审批时显示确认动画），并保留原有非 Hook 配置。修改前已在同目录保存 `settings.json.aibox-backup-<时间戳>` 备份。Claude 用户配置不进入 Git 仓库。重新开启 Claude Code 会话以载入新 Hook。

**2026-12-14 验收**：通过合成 stdin 执行 Copilot 的 3 个事件和 Claude 的 5 个事件；实际命令退出码均为 0、stdout 为空，移除响应丢弃参数后接口均返回 `{"ok":true}`。测试结束已发送 `idle` 清除确认通知。此验收覆盖命令执行与本机 HTTP 接收，尚不代表新会话中的自动触发或设备屏幕视觉效果已验证。

---

## 四、方案 C：接入编译 / 刷写脚本（`.bat` / PowerShell / Shell）

便携包 `dist/` 已自带一个零依赖的 **`notify.bat`**，也支持直接调用 Windows 内置 `curl.exe`：

### 1. 在任意 `.bat` 编译或刷写脚本中使用
```bat
@echo off
rem 开始时（可选：AIBOX 顶部显示工作中胶囊）
curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d "{\"state\":\"working\",\"app\":\"Flash\",\"sub\":\"building\"}" >nul 2>&1

rem === 原有编译 / 刷写命令 ===
call your_build_or_flash_command.bat

if %ERRORLEVEL%==0 (
    curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d "{\"state\":\"done\",\"app\":\"Flash\"}" >nul 2>&1
) else (
    curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d "{\"state\":\"error\",\"app\":\"Flash\",\"sub\":\"exit_%ERRORLEVEL%\"}" >nul 2>&1
)
```
> 也可直接调用同目录 `notify.bat`：`call "C:\path\to\dist\notify.bat" done Flash`。  
> 省略 `title` 时 AIBOX 会自动显示内置高清中文 **`Flash 任务完成`**（绿卡）或 **`Flash 执行出错`**（红卡），彻底避免 `.bat` 中文编码问题；超时 `-m 1` 仅 1 秒，未开伴侣也不影响原有脚本退出码。

### 2. 在 PowerShell（`.ps1`）脚本中使用
```powershell
curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d '{"state":"working","app":"Build"}' | Out-Null
# ... 原有编译/刷写命令 ...
if ($LASTEXITCODE -eq 0) {
    curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d '{"state":"done","app":"Build"}' | Out-Null
} else {
    curl.exe -s -m 1 -X POST "http://127.0.0.1:18080/ai" -d "{\"state\":\"error\",\"app\":\"Build\",\"sub\":\"exit_$LASTEXITCODE\"}" | Out-Null
}
```

---

## 五、三大类联动通知与支持的动画清单（供 AI 部署时自动选择）

`/notify` 与 `/ai` 接口（以及 `dist/notify.bat`）统一支持三大类视觉通知样式，并内置覆盖 **6,763 个 GB2312 国标简体汉字**的 `/storage` 全量中文字库，可自由推送任意中文标题与副标题：

| 类别 | `style` 值 | 视觉效果与适用场景 | 可选参数 |
|---|---|---|---|
| **1. 文字弹窗** | `card`（默认） | Apple 白色圆角卡片 + 图标徽章 + 标题/副标题，适合详情展示、简短状态汇报 | `color`（`blue`/`green`/`orange`/`red`/`purple`/`pink`）、`dur`（默认 30 秒）、`sticky` |
| **2. 闪烁通知** | `flash` | 全屏高饱和脉冲边框 + 260ms 反色呼吸卡片，余光极强，适合紧急告警、`PROD` 提示、重大失败 | `color`、`dur`（默认 30 秒）、`sticky` |
| **3. 启动动画通知** | `anim` | 全屏弹出多帧动图 + 底部彩色通知气泡，适合任务完成庆祝、AI 审批、会议/喝水/趣味提醒 | `anim`（见下表）、`color`、`dur`（默认 30 秒）、`sticky` |

> **强制手动取消开关（三类通知通用）**：传入 **`"sticky":true`**（或 `"sticky":1` / `"dur":-1` / URL 参数 `?sticky=1`）时，通知**永不自动超时关闭**，必须手动按设备任意物理键取消（或主动推送 `{"state":"idle"}` 远程关闭）。

### AI 部署自动选型与语义动画映射表（直接按场景套用）

> **致执行部署的 AI**：配置任意脚本、Hook、CI 或自动化通知时，请直接按事件语义选择下方有意义的 `anim` 名称（无需数字编号）。若同一类别导入了多套（如 `call_1.gif`、`call_2.gif`），传 `anim="call"` 会自动轮播，传 `anim="call_2"` 可精准指定；未放专属图时自动兜底到当前宠物包最贴切的动图。

| 触发场景 | 推荐 `style` | 推荐 `anim`（语义名） | 推荐 `color` | `sticky`（手动取消） | 未放专属图时的自动兜底 |
|---|---|---|---|---|---|
| **AI 正在执行工具/思考** | *(顶部胶囊)* `state=working` | — | — | `false` | — |
| **来电 / Teams / 飞书会议** | `anim`（或 `flash`） | **`call`** | `blue` | `true` | `ai_1` |
| **AI 等待审批 / 需人工确认** | `anim`（或 `flash`） | **`confirm`** | `orange` | `true` | `ai_2` |
| **AI 任务完成 / 部署成功** | `anim`（或 `card`） | **`success`** | `green` | `false`（`dur=8`） | `happy_1` |
| **编译失败 / 报错 / 紧急告警** | `flash`（或 `anim`） | **`alert`** | `red` | `true` | `dizzy_1` |
| **喝水提醒** | `anim` | **`water`** | `blue` | `false`（`dur=10`） | `idle_1` |
| **起身活动 / 护眼休息** | `anim` | **`rest`** | `green` | `false`（`dur=10`） | `offwork_1` |
| **外卖 / 快递到达** | `anim` | **`delivery`** | `pink` | `false`（`dur=10`） | `offwork_2` |
| **重要微信 / 飞书 / 邮件消息** | `anim`（或 `card`） | **`message`** | `purple` | 按重要度选 | `happy_2` |
| **编译 / 刷机 / 跑数任务** | `anim`（或 `card`） | **`build`** | `blue` | `false`（`dur=8`） | `coding_1` |
| **下班 / 发薪日 / 上线庆祝** | `anim` | **`celebrate`** | `orange` | `false`（`dur=10`） | `offwork_1` |

### 全部支持的 `anim` 参数取值一览
1. **10 大语义通知类别（推荐优先使用，每类支持 1~4 套）**：`call`、`confirm`、`success`、`alert`、`water`、`rest`、`delivery`、`message`、`build`、`celebrate`（单套文件 `call.gif`，多套加后缀 `call_1.gif`..`call_4.gif`；调用传 `call` 自动轮播，传 `call_2` 精准指定）。
2. **7 大宠物状态名**：`happy`、`ai`、`offwork`、`hot`、`dizzy`、`coding`、`idle`。
3. **宠物精确编号点名**：支持 `<状态>_<1..8>`（如 `happy_2`、`offwork_2`、`coding_2`、`ai_2`）。

## 六、部署后一键验收命令（Windows PowerShell / CMD）

执行下面命令，观察 AIBOX 屏幕是否依次弹出对应样式（均返回 `{"ok":true}`）：

```powershell
# 0. 工作中灵动岛胶囊（顶部蓝紫胶囊，不遮挡时钟）
curl.exe -s -X POST "http://127.0.0.1:18080/ai" -d "{\"state\":\"working\",\"app\":\"Copilot\",\"sub\":\"edit_file\"}"

# 1. 文字弹窗（card，自动关闭）
curl.exe -s -X POST "http://127.0.0.1:18080/notify" -d "{\"state\":\"done\",\"app\":\"Build\",\"title\":\"编译完成\",\"sub\":\"耗时 12s\",\"style\":\"card\",\"color\":\"green\"}"

# 2. 闪烁通知（flash + sticky=true，必须手动按设备任意键取消！）
curl.exe -s -X POST "http://127.0.0.1:18080/notify" -d "{\"state\":\"need_ok\",\"app\":\"Alert\",\"title\":\"紧急闪烁提醒\",\"sub\":\"请立即查看电脑屏幕\",\"style\":\"flash\",\"color\":\"red\",\"sticky\":true}"

# 3. 启动动画通知（anim）
curl.exe -s -X POST "http://127.0.0.1:18080/notify" -d "{\"state\":\"done\",\"app\":\"Pet\",\"title\":\"动画通知到达！\",\"style\":\"anim\",\"color\":\"pink\",\"anim\":\"happy\",\"dur\":8}"
```

---

## 六、在其他电脑上让 AI 自动部署的提示词模板

把 `dist/` 拷贝到公司电脑并双击运行 `aibox-agent.exe` 后，把下面这段话直接发给公司电脑上的 **Copilot / Claude Code**：

> 请阅读 `AI_HOOK_SETUP.md`，帮我完成以下自动部署并验收：
> 1. 为当前项目配置 VS Code GitHub Copilot 的 `.github/hooks/aibox.json`；
> 2. 合并配置本机 Claude Code 的 `%USERPROFILE%\.claude\settings.json`（保留我原有配置，只合并 `hooks`）；
> 3. 给本项目的编译/刷写脚本（如 `build.bat` / `flash.bat` / `build.ps1`）按文档第四节加上开始、成功、失败的 AIBOX 通知（不改变脚本原有退出码）；
> 4. 执行文档第五节的 `curl.exe` 命令验证 `http://127.0.0.1:18080/ai` 返回 `{"ok":true}` 并告诉我结果。
