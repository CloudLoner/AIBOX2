# 构建环境记录（ESP-IDF 5.5 + esp32s3）

本文件记录本机把 `aibox2_base` 从零编译通过的真实过程与坑点，供换机/重装复现。

## 1. 环境

| 项 | 值 |
|---|---|
| ESP-IDF | v5.5，路径 `deps\esp-idf`（Gitee 镜像克隆，自包含在本仓库） |
| 工具链 | `deps\espressif`（通过 `IDF_TOOLS_PATH` 指向本目录），gcc `esp-14.2.0_20241119` |
| Python | 本机 Python + `deps\espressif\python_env\` 虚拟环境 |
| 环境入口 | `. .\scripts\env.ps1`（自动配置 `IDF_PATH` 与 `IDF_TOOLS_PATH`） |

构建命令（PowerShell）：

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Target all
```

或手动进入环境：

```powershell
. .\scripts\env.ps1
cd firmware\base
idf.py build
```

## 2. 子模块：相对 URL 是"拉不下来"的真因

ESP-IDF 的 `.gitmodules` 里子模块 URL 写的是相对路径，例如：

```
[submodule "components/heap/tlsf"]
    url = ../../espressif/tlsf.git
```

相对 URL 会按 `esp-idf` 仓库自身的 remote 解析。若 esp-idf 是从 Gitee 镜像克隆的，就会去 `https://gitee.com/espressif/tlsf` 找 —— 该仓库不存在，于是 git 弹凭据框 / 卡住 / 报：

```
could not read Username for 'https://gitee.com'
```

**结论：不是网络不通，是 URL 解析到了不存在的仓库。** 处理方式二选一：

- 逐个覆盖成绝对 SSH URL：`git config submodule.<path>.url git@github.com:espressif/tlsf.git`，再 `git submodule update --init <path>`；
- 或者按本文件第 3 节的做法，直接把缺的源码落位（本机最终采用这一路径，因为 Windows 端到 GitHub 的 SSH/HTTPS 时通时断）。

已做的清理（目的是让 IDF 的 `git_submodule_check` 不再联网）：

- 删除 `components/openthread`、`components/esp_hid`、`components/cmock`，并 `git rm -r --cached` 清掉对应 gitlink；
- `components/bt` 恢复源码（protocomm 依赖 `bt` 的组件解析），其 7 个子模块用空占位 git 仓库满足 `git submodule status`；
- 目标状态：`git submodule status --recursive` 里 **没有以 `-` 开头的行**（当前 19 项，`-` 计数 0）。

## 3. 缺源码组件的落位清单

全部落在 `deps\esp-idf\components\` 下，源码包缓存在 `deps\offline-tarballs\`（tarball，`tar -xzf ... --strip-components=1` 解开后在该目录 `git init && git add -A && git commit`）：

| 组件路径 | 缓存包 |
|---|---|
| `heap/tlsf` | `tlsf-2867f68.tar.gz` |
| `json/cJSON` | `cJSON-8f2beb5.tar.gz` |
| `esp_phy/lib` | `esp-phy-lib-f6746ce.tar.gz` |
| `esp_wifi/lib` | `esp32-wifi-lib-8a1b7bb.tar.gz` |
| `esp_coex/lib` | `esp-coex-lib-c62361f.tar.gz` |
| `bootloader/subproject/components/micro-ecc/micro-ecc` | `micro-ecc-24c60e2.tar.gz` |

## 4. micro-ecc：必须用 IDF 锁定的提交，不能用 master

`bootloader` 编译安全启动相关代码时，会编译：

```
components/bootloader/subproject/components/micro-ecc/uECC_verify_antifault.c
```

该文件第一行是 `#include "micro-ecc/uECC.c"`，并直接调用 `uECC.c` 里的 **static** 函数 `XYcZ_add()` / `apply_z()`。所以这里的 `uECC.c` 必须与 IDF 的适配层版本一致。

**坑**：GitHub master 的 `XYcZ_add()` 已改成 6 参数（多一个 `sub` 输出参数），直接拿 master 会报：

```
uECC_verify_antifault.c:83:5: error: too few arguments to function 'XYcZ_add'
uECC_verify_antifault.c:83:44: error: passing argument 5 of 'XYcZ_add' from incompatible pointer type
```

**正确做法**：用 esp-idf 仓库里记录的 gitlink 提交号取源码。

```powershell
cd deps\esp-idf
git ls-tree HEAD components/bootloader/subproject/components/micro-ecc/micro-ecc
# 160000 commit 24c60e243580c7868f4334a1ba3123481fe1aa48   <- 就是这个提交
```

在该提交下 `XYcZ_add()` 是 5 参数（`X1,Y1,X2,Y2,curve`），与 `uECC_verify_antifault.c` 的调用完全匹配。当前已落位的即是 24c60e2。

组件目录结构必须是：

```
components/bootloader/subproject/components/micro-ecc/
├── CMakeLists.txt                    # SRCS "uECC_verify_antifault.c" INCLUDE_DIRS . micro-ecc
├── uECC_verify_antifault.c
├── uECC_verify_antifault.h
└── micro-ecc/                        # kmackay 源码：uECC.c / uECC.h / *.inc ...
```

注意：**不要**把整个 `micro-ecc` 组件目录改名或删除来"跳过"它。`bootloader_support` 会以硬依赖解析该组件名，改名后报 `Failed to resolve component 'micro-ecc'`，编译直接停。

## 5. 网络通道实测（Windows 本机 → GitHub）

| 通道 | 结果 |
|---|---|
| `codeload.github.com`（HTTPS） | TLS 握手失败：`curl (35) schannel: failed to receive handshake`，`--http1.1` 同样失败 |
| GitHub SSH 22 / 443 | 间歇断：`Connection closed by 198.18.x.x port 22/443` |
| `gitclone.com` | 502 |
| `hub.fastgit.xyz` | TLS 失败 |
| `gitee.com` | 稳定可用（esp-idf、lvgl 镜像均由此拉取；`gitee.com/mirrors/lvgl.git` 有 v9.2.2 tag） |
| ESP 组件注册表（`components.espressif.com/.cn`、`components-file.espressif.*`） | SSL 失败 / 403 |
| **云主机（Linux）** | 可直连 GitHub，`git clone` 秒成 |
| `aka.doubaocdn.com`（Windows 下载） | 必须加 `curl.exe --ssl-no-revoke`，否则 `CRYPT_E_REVOCATION_OFFLINE (0x80092013)` |

因此缺 GitHub 源码时的可行通路是：**云主机 clone → 打包 tar.gz → 上传得到 `aka.doubaocdn.com/s/xxx` → 本机 `curl.exe -L --ssl-no-revoke` 下载 → 解压落位**。本次 micro-ecc 就是这样取的。

## 6. 本项目自身的编译期修复（代码侧）

| 报错 | 修复 |
|---|---|
| `ESP_ERR_IN_PROGRESS undeclared`（`ota_svc.c`） | 改为 `ESP_ERR_INVALID_STATE` |
| `board_lcd.c` 未声明 `ESP_RETURN_ON_ERROR` | 补 `#include "esp_check.h"` |
| `ui_apps.c` 未声明 `esp_flash_get_size` | 组件 `REQUIRES` 追加 `spi_flash` |
| 组件管理器不可达导致解析失败 | `main/idf_component.yml` 只留 `dependencies: idf: ">=5.3"`；TCA9555 改自写 `board_ioex.c`；按键改自写轮询 |
| `lvgl/examples is not a directory` | LVGL 全量 robocopy 补回，删掉组件自带的 `idf_component.yml` / `.github` / `.devcontainer` |

## 7. 当前产物与未验证项

- `build/aibox2_base.bin` 1,341,872 B；`build/bootloader/bootloader.bin` 21,184 B；`build/partition_table/partition-table.bin` 3,072 B；`build/ota_data_initial.bin` 8,192 B。
- **未做**：真机烧写、串口验证、屏幕点亮、Wi-Fi 配网、OTA 实升 —— 这些需要板子在手，代码侧无法替代。
- **未确认的硬件参数**：ES8389 的 7 位 I2C 地址（代码暂定 `0x10`，待数据手册核对）；Flash 实际容量（按 16MB 规划，建议 `esptool flash_id` 实测）。
