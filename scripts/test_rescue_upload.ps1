# 测试恢复固件的网页刷机：临时连它的热点上传固件，之后自动切回原 Wi-Fi
$ErrorActionPreference = "Continue"

$AiboxRoot = Split-Path -Parent $PSScriptRoot
$wlanProfile = Join-Path $PSScriptRoot "wlan-profiles\aibox2_rescue.xml"
$appBin = Join-Path $AiboxRoot "firmware\base\build\aibox2_base.bin"
netsh wlan add profile filename="$wlanProfile" user=current | Out-Null

Write-Host "== 连接恢复热点 =="
netsh wlan connect name="AIBOX2-RECOVERY-CBB0" ssid="AIBOX2-RECOVERY-CBB0" | Out-Null
Start-Sleep -Seconds 7
netsh wlan show interfaces | Select-String -Pattern "SSID|State"

Write-Host "== 打开恢复页面 =="
$page = curl.exe -s --max-time 8 http://192.168.4.1/
if ($page) { "PAGE_OK len=" + $page.Length } else { "PAGE_FAIL" }

Write-Host "== 上传固件 =="
$out = curl.exe -s --max-time 90 -o NUL -w "HTTP:%{http_code} UP:%{size_upload}" `
  -X POST -H "Content-Type: application/octet-stream" `
  --data-binary "@$appBin" `
  http://192.168.4.1/upload
Write-Host "UPLOAD $out"

Write-Host "== 等待设备重启 =="
Start-Sleep -Seconds 8

Write-Host "== 切回原 Wi-Fi =="
netsh wlan connect name="CMCC-YGhX-5G" | Out-Null
Start-Sleep -Seconds 8
netsh wlan show interfaces | Select-String -Pattern "SSID|State"
Write-Host "== 完成 =="
