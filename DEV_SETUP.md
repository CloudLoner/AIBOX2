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

> 默认开启乐鑫国内镜像加速（`dl.espressif.cn` + 清华 PyPI）；如需直连 GitHub 可加参数 `-ChinaMirror:$false`。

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
