<#
.SYNOPSIS
  AIBOX 新电脑一键开发环境初始化脚本（Windows PowerShell）
.DESCRIPTION
  自动拉取 ESP-IDF v5.5 (仅 esp32s3 工具链) 到 deps/、检查 CMake/MinGW、
  安装 Python 辅助依赖 (pyserial / Pillow)、生成全量国标中文字库并预编译 PC 伴侣。
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\setup_dev.ps1
  powershell -ExecutionPolicy Bypass -File scripts\setup_dev.ps1 -ChinaMirror:$false
#>
param(
    [bool]$ChinaMirror = $true,
    [switch]$SkipIdf,
    [switch]$SkipAgentBuild,
    [string]$Proxy = ""
)

$ErrorActionPreference = "Stop"
if ($Proxy) {
    $env:HTTP_PROXY = $Proxy
    $env:HTTPS_PROXY = $Proxy
    $env:NO_PROXY = "localhost,127.0.0.1"
}
$RepoRoot   = Split-Path -Parent $PSScriptRoot
$DepsDir    = Join-Path $RepoRoot "deps"
$IdfDir     = Join-Path $DepsDir  "esp-idf"
$ToolsDir   = Join-Path $DepsDir  "espressif"
$IdfTag     = "v5.5"

Write-Host "====================================================" -ForegroundColor Cyan
Write-Host "  AIBOX Desk Companion 开发环境一键初始化 ($IdfTag)" -ForegroundColor Cyan
Write-Host "====================================================" -ForegroundColor Cyan

# 1. 检查基础命令（Git / Python / CMake / g++）
function Require-Cmd($name, $wingetId) {
    if (-not (Get-Command $name -ErrorAction SilentlyContinue)) {
        Write-Host "[!] 未检测到 $name，尝试通过 winget 安装 ($wingetId)..." -ForegroundColor Yellow
        if (Get-Command winget -ErrorAction SilentlyContinue) {
            winget install --id $wingetId -e --accept-package-agreements --accept-source-agreements
        } else {
            throw "未找到 $name 且系统无 winget，请手动安装 $name 后重试。"
        }
    } else {
        Write-Host "[OK] 已检测到 $name" -ForegroundColor Green
    }
}

Require-Cmd "git"    "Git.Git"
Require-Cmd "python" "Python.Python.3.12"
Require-Cmd "cmake"  "Kitware.CMake"
if (-not (Get-Command g++ -ErrorAction SilentlyContinue)) {
    Write-Host "[!] 未检测到 MinGW g++（编译 aibox-agent.exe 需要），尝试安装 BrechtSanders.WinLibs.POSIX.UCRT..." -ForegroundColor Yellow
    if (Get-Command winget -ErrorAction SilentlyContinue) {
        winget install --id BrechtSanders.WinLibs.POSIX.UCRT -e --accept-package-agreements --accept-source-agreements
        Write-Host "[提示] 若安装完 MinGW 仍提示找不到 g++，请重开一个 PowerShell 窗口再运行本脚本。" -ForegroundColor Yellow
    }
} else {
    Write-Host "[OK] 已检测到 g++" -ForegroundColor Green
}

# 2. 安装 Python 辅助库（串口截屏 / 动图处理 / 字库生成）
Write-Host "`n== 1. 安装 Python 辅助依赖 (pyserial, Pillow) ==" -ForegroundColor Cyan
$pipArgs = @("-m", "pip", "install", "--upgrade", "pyserial", "Pillow")
if ($ChinaMirror) {
    $pipArgs += @("-i", "https://pypi.tuna.tsinghua.edu.cn/simple")
}
& python @pipArgs

# 3. 拉取 ESP-IDF v5.5 并仅安装 esp32s3 工具链到 deps/
if (-not $SkipIdf) {
    Write-Host "`n== 2. 初始化 ESP-IDF $IdfTag 到 $IdfDir ==" -ForegroundColor Cyan
    New-Item -ItemType Directory -Force -Path $DepsDir | Out-Null

    if ($ChinaMirror) {
        $env:IDF_GITHUB_ASSETS = "dl.espressif.cn/github_assets"
        $env:PIP_INDEX_URL     = "https://pypi.tuna.tsinghua.edu.cn/simple"
        Write-Host "[加速] 已启用乐鑫国内镜像 dl.espressif.cn" -ForegroundColor Green
    }

    if (-not (Test-Path (Join-Path $IdfDir "export.ps1"))) {
        git clone --depth 1 --branch $IdfTag https://github.com/espressif/esp-idf.git $IdfDir
        if ($LASTEXITCODE -ne 0) { throw "ESP-IDF 克隆失败，请检查网络或代理后重试。" }
    } else {
        Write-Host "[OK] 已存在 $IdfDir，跳过克隆" -ForegroundColor Green
    }

    git -C $IdfDir submodule update --init --recursive --depth 1
    if ($LASTEXITCODE -ne 0) { throw "ESP-IDF 子模块下载失败，请检查网络或代理后重试；已下载内容会保留。" }

    Write-Host "`n== 3. 安装 ESP32-S3 编译工具链到 $ToolsDir ==" -ForegroundColor Cyan
    $env:IDF_PATH       = $IdfDir
    $env:IDF_TOOLS_PATH = $ToolsDir
    & (Join-Path $IdfDir "install.ps1") esp32s3
    if ($LASTEXITCODE -ne 0) { throw "ESP-IDF 工具链安装失败。" }
}

# 3.5 拉取 LVGL v9.2.2 到 firmware/base/components/lvgl
$LvglDir = Join-Path $RepoRoot "firmware\base\components\lvgl"
if (-not (Test-Path (Join-Path $LvglDir "lvgl.h"))) {
    Write-Host "`n== 3.5 拉取 LVGL v9.2.2 到 $LvglDir ==" -ForegroundColor Cyan
    git clone --depth 1 --branch v9.2.2 https://github.com/lvgl/lvgl.git $LvglDir
    if ($LASTEXITCODE -ne 0) { throw "LVGL v9.2.2 克隆失败，请检查网络或代理后重试。" }
} else {
    Write-Host "[OK] 已存在 LVGL v9.2.2，跳过克隆" -ForegroundColor Green
}

# 4. 生成 6,910 字形全量 GB2312 中文字库 (cn14.bin / cn16.bin)
Write-Host "`n== 4. 生成全量 GB2312 中文字库 (cn14.bin / cn16.bin) ==" -ForegroundColor Cyan
& python (Join-Path $RepoRoot "scripts\gen_storage_cn_font.py")

# 5. 预编译 PC 伴侣 aibox-agent.exe
if (-not $SkipAgentBuild -and (Get-Command g++ -ErrorAction SilentlyContinue)) {
    Write-Host "`n== 5. 编译 PC 伴侣 (aibox-agent.exe) ==" -ForegroundColor Cyan
    $AgentSrc = Join-Path $RepoRoot "desk-companion\pc-agent"
    $AgentBld = Join-Path $AgentSrc "build"
    cmake -S $AgentSrc -B $AgentBld -G "MinGW Makefiles"
    cmake --build $AgentBld --config Release -j
    if ($LASTEXITCODE -eq 0) {
        Copy-Item (Join-Path $AgentBld "aibox-agent.exe") (Join-Path $RepoRoot "desk-companion\dist\aibox-agent.exe") -Force
        Write-Host "[OK] 已生成 desk-companion\dist\aibox-agent.exe" -ForegroundColor Green
    }
}

Write-Host "`n====================================================" -ForegroundColor Green
Write-Host "  初始化全部完成！常用命令：" -ForegroundColor Green
Write-Host "  1. 编译固件：  powershell -File scripts\build.ps1 -Target base" -ForegroundColor White
Write-Host "  2. 打包便携包：powershell -File scripts\package_portable.ps1" -ForegroundColor White
Write-Host "  3. 上传中文字库：python scripts\upload_cn_fonts.py COM3" -ForegroundColor White
Write-Host "====================================================" -ForegroundColor Green
