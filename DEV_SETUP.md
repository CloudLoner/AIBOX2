# AIBOX 新电脑开发环境快速搭建指南

> 仓库已通过 `.gitignore` 排除了 `deps/`（5.4 GB）、`vendor/` 与 `build/` 产物，仅保留源码、脚本、文档与 `04_pet-pack` 动图资产（整体约 20 MB）。

---

## 一、新电脑 3 步拉齐开发环境

```powershell
# 1. 克隆仓库
git clone <你的仓库地址> AIBOX
cd AIBOX

# 2. 一键初始化全部依赖（ESP-IDF v5.5 + esp32s3 工具链 + Python 库 + 中文字库 + PC 伴侣）
powershell -ExecutionPolicy Bypass -File scripts\setup_dev.ps1
```

> 默认开启乐鑫工具链下载镜像（`dl.espressif.cn`）和清华 PyPI 镜像；`-ChinaMirror:$false` 可关闭这些镜像，但不会改变 GitHub 仓库的代理设置。

### ESP-IDF 下载失败与脚本改动

如果下载子模块时出现 `Recv failure: Connection was reset` 或 `Failed to connect to github.com:443`，说明 GitHub 网络连接失败，并非代码或编译错误。后续的指定提交下载失败信息可能是网络中断的结果，不代表提交不存在。国内工具链镜像不会自动代理 GitHub 主仓库及子模块。

初始化脚本已作以下改动：

- 新增可选 `-Proxy` 参数，设置当前 PowerShell 进程的 `HTTP_PROXY` 和 `HTTPS_PROXY`，不修改全局 Git 配置；`localhost` 和 `127.0.0.1` 不走代理。不传该参数时沿用已有环境设置。
- 主仓库克隆与子模块下载分开执行。即使 `deps/esp-idf/export.ps1` 已存在，也会执行 `git submodule update --init --recursive --depth 1`，补齐未完成的子模块。
- 子模块下载失败时停止后续工具链安装，保留已下载内容，修复网络后重跑即可，无需删除 `deps/esp-idf`。

需要代理时，将下面的占位地址替换为本机可用代理，从仓库根目录继续初始化：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\setup_dev.ps1 -Proxy "http://<proxy-host>:<proxy-port>"
```

仅补齐子模块并检查状态，不执行工具链安装或 PC 伴侣编译：

```powershell
git -c http.proxy="http://<proxy-host>:<proxy-port>" -C deps/esp-idf submodule update --init --recursive --depth 1
git -C deps/esp-idf submodule status --recursive
```

不需要代理时，省略 `-Proxy` 或 `-c http.proxy=...`。子模块状态每行应以空格开头；`-` 表示未初始化，`+` 表示提交与主仓库记录不一致，`U` 表示冲突。

**2026-12-13 验证记录**：已成功补齐全部 25 个递归子模块，均处于主仓库记录的提交；`esp-mqtt` 已签出 `cac1552e62b0474c162547b7cce345d7cd1aecfe`。脚本语法及模拟的首次克隆、已有仓库续跑、下载失败停止分支验证通过。本次未执行后续工具链安装或编译。

---

## 二、日常开发常用命令

### 1. 编译与刷写 ESP32-S3 固件（保留 `nvs` 与 11 MB `/storage`）
```powershell
# 编译主固件
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target base

# 刷写前先右键托盘勾选 Pause Serial (Flash Mode) 释放 COM 口
$py = "deps\espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe"
& $py -m esptool --chip esp32s3 -p COM3 -b 460800 --before default_reset --after hard_reset `
  write_flash --flash_mode dio --flash_size 16MB --flash_freq 80m `
  0x20000 firmware\base\build\aibox2_base.bin
```
> **首次刷机（全新板子或首次切 16MB 分区表）**：请同时烧录 `0x8000 firmware\base\build\partition_table\partition-table.bin`，开机挂载 11MB `/storage` 后再执行一次 `python scripts\upload_cn_fonts.py COM3` 写入 6,910 字形全量国标中文字库。

### 2. 编译 PC 伴侣 & 生成公司绿色便携包
```powershell
# 一键编译最新 aibox-agent.exe 并打包成便携 ZIP
powershell -ExecutionPolicy Bypass -File scripts\package_portable.ps1
# 产物位置：desk-companion\release\AIBOX-DeskCompanion-Portable.zip
```

### 3. 串口真实截屏验证
```powershell
# 先释放 COM3
python scripts\screenshot.py COM3 screenshot.png
```
