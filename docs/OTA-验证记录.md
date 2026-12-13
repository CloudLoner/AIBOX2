# AIBOX 2 基座固件 · Wi‑Fi OTA 验证记录（2026‑11‑17）

## 架构（无独立双 bank，一份"带 WiFi 的底座"）
分区表 `factory(0x20000, 1.25MB) / ota_0(0x160000, 1.85MB) / ota_1(0x330000, 1.85MB) / storage(0x500000, 11MB)`

- `factory` = 恢复固件（987,184 B，版本 `0.1.1-recovery`）：开机检查 ota_0/ota_1 是否有可启动镜像（`0xE9` 头 + otadata 状态，跳过 ABORTED/INVALID），有则交回，连续 3 次失败留驻。
- 恢复固件暴露热点 `AIBOX2-RECOVERY-XXXX`（192.168.4.1，开放）+ 网页：`POST /upload` 原始字节刷写、`POST /url` 在线拉取、`POST /reboot`。
- 主固件侧 OTA：manifest 检查（跟随 3xx）→ 下载写入备用槽 → sha256 回读复核 → 切分区重启 → `self-test passed` 后 `mark app valid`，20s 内未确认则自动回滚。

## 本轮实测结果（COM3，真机）

### 1. 正常链（清 otadata + nvs → 上电）
bootloader → factory → 恢复固件 handoff → 主固件 `self-test passed -> mark app valid`、`rollback cancelled`，心跳 10s 稳定，heap ≈ 8.45 MB。

### 2. 故障链 + 网页刷回（已验证成功）
1. 擦除 `0x160000` 首 4KB（破坏 `E9 06 02 4F` 镜像头）
2. 上电后恢复固件留驻：`rescue alive: ota_0=VALID ota_1=未使用 heap=259776`，热点广播
3. PC 连 `AIBOX2-RECOVERY-CBB0`（BSSID `30:ed:a0:aa:cb:b1`）
4. `PAGE_OK len=1809` → `UPLOAD HTTP:200 UP:1338448`
5. 设备重启回到主固件，心跳正常
6. 脚本自动切回 `CMCC-YGhX-5G`（日志 `D:\esp\rescue_test.log`）

### 3. 配网
门户扫到的 2.4G 列表（设备实测）：`201`(-29/ch7)、**`CMCC99`**(-49/ch6)、`CMCC-eTHU`(-52/ch1)、`Xiaomi_717F`(-55/ch2)。
注意：设备侧真实 SSID 是 **`CMCC99`**（不是 `CMCC-99`）；填错会一直重连失败，需清 NVS 重新配网。
正确配置 `POST /save`（ssid=CMCC99、pass=77889455、ota_url=manifest）→ `SAVE HTTP:200` → 重启联网成功：`wifi=up ssid=CMCC99 rssi=-49`，IP `192.168.1.24`。

### 4. Wi‑Fi OTA 端到端（已验证成功）
```
ota autocheck → 检查更新 → manifest body 200
current 0.1.0 / remote 0.1.1
esp_https_ota: Writing to <ota_1> partition at offset 0x330000
下载 0% → 100%（约 42s，~32 KB/s）
校验镜像 sha256 → 通过
升级完成，重启中
boot: Loaded app from partition at offset 0x330000
app_init: App version 0.1.1
self-test passed -> mark app valid / rollback cancelled
```
升级后仍连 `CMCC99`（-50 dBm），IP 192.168.1.24，心跳稳定，heap ≈ 8.45 MB。

### 5. 收尾状态
当前设备运行 **0.1.2**（来自 ota_0，经恢复固件交接），更新检查正常：
`current 0.1.2 / remote 0.1.1 → 已是最新 (0.1.2)`。

## OTA 素材（公网）
- 0.1.2 镜像：`releases\ota\aibox2_base_0.1.2.bin`，1,338,640 B，sha256 `0ae85491921bdeecfc9f17f525d5d7747bccd965b7fb13d9d53bf433118c3148`，链接 `https://aka.doubaocdn.com/s/JsNXfQkdXm`
- manifest：`releases\ota\manifest_public.json`，链接 `https://aka.doubaocdn.com/s/f8VkBOTWzC`
- 0.1.1 镜像（历史，已验证可升级）：`https://aka.doubaocdn.com/s/bYKfiVXT1S`，sha256 `b68ba72a…0fe10ee6`，manifest `https://aka.doubaocdn.com/s/UzbDvS5IAS`

## 本轮修的两个坑
1. **manifest 302 不跟随**：`esp_http_client_open` 这条底层路径不处理跳转。改用 `esp_http_client_perform` + `max_redirection_count=5` + 事件里收 body。
2. **302 响应体污染**：短链 302 自带 `Content-Length: 2` 的 `{}`，拼到 200 响应前面导致 JSON 解析成空对象。改为只收 `status==200` 的数据事件。

## 复现命令
- 全量刷写：`powershell -ExecutionPolicy Bypass -File scripts\flash_all.ps1`
- 抓日志：`python scripts\capture_all.py 60`
- 配网（会临时切热点并自动切回）：`powershell -ExecutionPolicy Bypass -File scripts\provision.ps1`
- 故障注入 + 网页刷回：擦 `0x160000 0x1000` → 上电 → `scripts\test_rescue_upload.ps1`
</content>
