# AIBOX 2 一键全量刷写（三层镜像 + 清 otadata）
# 用法：powershell -ExecutionPolicy Bypass -File scripts\flash_all.ps1 [-Port COM3]
param([string]$Port = "COM3")

$ErrorActionPreference = "Stop"
$AiboxRoot = Split-Path -Parent $PSScriptRoot

. (Join-Path $PSScriptRoot "env.ps1") | Out-Null

$fw  = Join-Path $AiboxRoot "firmware\base"
$rec = Join-Path $AiboxRoot "firmware\recovery"

Write-Host "== 构建主固件 =="
Push-Location -LiteralPath $fw
try {
    idf.py build | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "主固件构建失败" }
} finally {
    Pop-Location
}

Write-Host "== 构建恢复固件 =="
Push-Location -LiteralPath $rec
try {
    idf.py build | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "恢复固件构建失败" }
} finally {
    Pop-Location
}

$table = Join-Path $fw "build\partition_table\partition-table.bin"
$bl    = Join-Path $fw "build\bootloader\bootloader.bin"
$app   = Join-Path $fw "build\aibox2_base.bin"
$resc  = Join-Path $rec "build\aibox2_recovery.bin"

Write-Host "== 清 otadata（强制重新判定启动分区）=="
python -m esptool --chip esp32s3 -p $Port -b 921600 erase_region 0xF000 0x2000

Write-Host "== 写入 bootloader / 分区表 / 恢复固件 / 主固件 =="
python -m esptool --chip esp32s3 -p $Port -b 460800 write_flash `
  --flash_mode dio --flash_freq 80m --flash_size 16MB `
  0x0      $bl `
  0x8000   $table `
  0x20000  $resc `
  0x160000 $app
if ($LASTEXITCODE -ne 0) { throw "写 flash 失败" }

Write-Host "完成：恢复固件 -> factory(0x20000)，主固件 -> ota_0(0x160000)；otadata 已清，开机由恢复固件交接"
