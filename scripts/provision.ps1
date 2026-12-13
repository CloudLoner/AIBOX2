# 给 AIBOX2 配网：写 Wi-Fi(CMCC-99) + 升级服务器地址，然后自动切回原 Wi-Fi
$ErrorActionPreference = "Continue"
$manifest = "https://aka.doubaocdn.com/s/UzbDvS5IAS"
$ssid = "CMCC99"
$pass = "77889455"

$wlanProfile = Join-Path $PSScriptRoot "wlan-profiles\aibox2_ap.xml"
netsh wlan add profile filename="$wlanProfile" user=current | Out-Null

Write-Host "== connect AIBOX2-CBB0 =="
netsh wlan connect name="AIBOX2-CBB0" ssid="AIBOX2-CBB0" | Out-Null
Start-Sleep -Seconds 7
netsh wlan show interfaces | Select-String -Pattern "SSID|State"

Write-Host "== read portal =="
$page = curl.exe -s --max-time 10 http://192.168.4.1/
if ($page) {
  $page | Select-String -Pattern "CMCC" -AllMatches | ForEach-Object { "PORTAL_SSID_HINT: " + $_.Line }
  "PORTAL_LEN=" + $page.Length
} else { "PORTAL_FAIL" }

Write-Host "== post credentials =="
$body = "ssid=$ssid&pass=$pass&ota_url=" + [uri]::EscapeDataString($manifest)
$out = curl.exe -s --max-time 12 -o NUL -w "HTTP:%{http_code}" -X POST `
  -H "Content-Type: application/x-www-form-urlencoded" `
  --data $body http://192.168.4.1/save
Write-Host "SAVE $out"

Start-Sleep -Seconds 6
Write-Host "== restore wifi =="
netsh wlan connect name="CMCC-YGhX-5G" | Out-Null
Start-Sleep -Seconds 8
netsh wlan show interfaces | Select-String -Pattern "SSID|State"
Write-Host "== done =="
