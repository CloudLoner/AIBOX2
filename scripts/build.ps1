# 一键构建 AIBOX2 固件（使用本目录 deps/ 下的 ESP-IDF 与工具链）
# 用法：
#   powershell -ExecutionPolicy Bypass -File scripts\build.ps1 [-Target base|recovery|all] [-Clean] [-Flash -Port COM3 [-Monitor]]
param(
    [ValidateSet("base", "recovery", "all")]
    [string]$Target = "base",
    [string]$Port = "",
    [switch]$Clean,
    [switch]$Flash,
    [switch]$Monitor
)

$ErrorActionPreference = "Stop"
$AiboxRoot = Split-Path -Parent $PSScriptRoot

. (Join-Path $PSScriptRoot "env.ps1")

function Build-Project([string]$ProjectDir) {
    Push-Location -LiteralPath $ProjectDir
    try {
        if ($Clean -and (Test-Path -LiteralPath "build")) {
            Remove-Item -LiteralPath "build" -Recurse -Force
        }
        if (-not (Test-Path -LiteralPath "build")) {
            idf.py set-target esp32s3
        }
        idf.py build
        if ($LASTEXITCODE -ne 0) { throw "Build failed in $ProjectDir" }
    } finally {
        Pop-Location
    }
}

$baseDir = Join-Path $AiboxRoot "firmware\base"
$recDir  = Join-Path $AiboxRoot "firmware\recovery"

if ($Target -eq "base" -or $Target -eq "all") {
    Write-Host "== 构建主固件 (firmware/base) =="
    Build-Project $baseDir
}
if ($Target -eq "recovery" -or $Target -eq "all") {
    Write-Host "== 构建恢复固件 (firmware/recovery) =="
    Build-Project $recDir
}

if ($Flash) {
    if (-not $Port) { throw "Use -Port COM3 with -Flash" }
    $flashDir = if ($Target -eq "recovery") { $recDir } else { $baseDir }
    Push-Location -LiteralPath $flashDir
    try {
        idf.py -p $Port flash
        if ($LASTEXITCODE -ne 0) { throw "Flash failed" }
        if ($Monitor) { idf.py -p $Port monitor }
    } finally {
        Pop-Location
    }
}
