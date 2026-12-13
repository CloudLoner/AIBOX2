<#
.SYNOPSIS
  一键打包 AIBOX 工位桌搭伴侣（公司电脑绿色便携包，免安装、免管理员/UAC）
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File scripts\package_portable.ps1
#>
param(
    [switch]$SkipBuild,
    [switch]$IncludeAllPacks
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$DistDir  = Join-Path $RepoRoot "desk-companion\dist"
$BuildDir = Join-Path $RepoRoot "desk-companion\pc-agent\build"
$RelRoot  = Join-Path $RepoRoot "desk-companion\release"
$PkgDir   = Join-Path $RelRoot "AIBOX-DeskCompanion"
$ZipPath  = Join-Path $RelRoot "AIBOX-DeskCompanion-Portable.zip"

if (-not $SkipBuild) {
    Write-Host "== 1. 编译最新版 aibox-agent.exe ==" -ForegroundColor Cyan
    cmake --build $BuildDir --config Release
    if ($LASTEXITCODE -ne 0) { throw "Build failed!" }
    Copy-Item (Join-Path $BuildDir "aibox-agent.exe") (Join-Path $DistDir "aibox-agent.exe") -Force
}

Write-Host "== 2. 组装绿色便携目录：$PkgDir ==" -ForegroundColor Cyan
if (Test-Path $PkgDir) { Remove-Item $PkgDir -Recurse -Force }
New-Item -ItemType Directory -Force -Path $PkgDir | Out-Null

# 核心单文件与脚本
$coreFiles = @("aibox-agent.exe", "config.ini", "notify.bat", "AI_HOOK_SETUP.md")
foreach ($f in $coreFiles) {
    $src = Join-Path $DistDir $f
    if (Test-Path $src) { Copy-Item $src (Join-Path $PkgDir $f) -Force }
}

# 宠物动图包目录（默认打包 04_pet-pack，-IncludeAllPacks 打包全部）
$pkgPacks = Join-Path $PkgDir "pet-packs"
New-Item -ItemType Directory -Force -Path $pkgPacks | Out-Null
$readmePack = Join-Path $DistDir "pet-packs\README.md"
if (Test-Path $readmePack) { Copy-Item $readmePack $pkgPacks -Force }

if ($IncludeAllPacks) {
    Get-ChildItem (Join-Path $DistDir "pet-packs") -Directory | ForEach-Object {
        Copy-Item $_.FullName (Join-Path $pkgPacks $_.Name) -Recurse -Force
    }
} else {
    $p04 = Join-Path $DistDir "pet-packs\04_pet-pack"
    if (Test-Path $p04) { Copy-Item $p04 (Join-Path $pkgPacks "04_pet-pack") -Recurse -Force }
    New-Item -ItemType Directory -Force -Path (Join-Path $pkgPacks "custom") | Out-Null
}

# 全量 GB2312 字库备份（如需重传字库可直接用）
$fontsSrc = Join-Path $DistDir "fonts"
if (Test-Path $fontsSrc) {
    Copy-Item $fontsSrc (Join-Path $PkgDir "fonts") -Recurse -Force
}

# 便携一键辅助脚本（免 UAC 开机自启 / 取消自启）
@"
@echo off
chcp 65001 >nul
set "EXE=%~dp0aibox-agent.exe"
reg add "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v "AIBOX_DeskCompanion" /t REG_SZ /d "\"%EXE%\"" /f >nul
if %ERRORLEVEL%==0 (
    echo [OK] 已开启免 UAC 开机自启：%EXE%
) else (
    echo [ERR] 写入启动项失败
)
pause
"@ | Set-Content -Path (Join-Path $PkgDir "开启开机自启.bat") -Encoding UTF8

@"
@echo off
chcp 65001 >nul
reg delete "HKCU\Software\Microsoft\Windows\CurrentVersion\Run" /v "AIBOX_DeskCompanion" /f >nul 2>&1
echo [OK] 已取消开机自启。
pause
"@ | Set-Content -Path (Join-Path $PkgDir "取消开机自启.bat") -Encoding UTF8

@"
AIBOX 工位桌搭伴侣 — 公司电脑绿色便携包使用说明
================================================

1. 直接双击 `aibox-agent.exe` 即可运行（免安装、免管理员权限、零外部 DLL、约 3.4 MB 内存、0% 空闲 CPU）。
2. 插上 AIBOX USB 线后，伴侣会自动发现串口并同步时间、CPU/内存与天气（若公司断外网，双击托盘图标勾选“纯离线模式”）。
3. 开机自启（免 UAC）：
   - 方式 A：右键右下角蓝青色托盘图标 -> 勾选 `Auto-Start on Login (免UAC开机自启)`；
   - 方式 B：直接双击本目录里的 `开启开机自启.bat`（取消则双击 `取消开机自启.bat`）。
4. 切换/追加宠物与通知动图：
   - 将动图包放入 `pet-packs\<包名>\`，右键托盘 -> `Pet Packs` 一键切换或追加。
5. 接入 Copilot / Claude Code / 编译脚本通知：
   - 把本目录里的 `AI_HOOK_SETUP.md` 直接发给公司电脑上的 AI，让它自动帮你配好全部 Hook！
"@ | Set-Content -Path (Join-Path $PkgDir "使用说明.txt") -Encoding UTF8

Write-Host "== 3. 压缩生成便携 ZIP：$ZipPath ==" -ForegroundColor Cyan
if (Test-Path $ZipPath) { Remove-Item $ZipPath -Force }
Compress-Archive -Path "$PkgDir\*" -DestinationPath $ZipPath -CompressionLevel Optimal

$zipMB = [math]::Round((Get-Item $ZipPath).Length / 1MB, 2)
Write-Host "打包完成！$ZipPath ($zipMB MB)" -ForegroundColor Green
