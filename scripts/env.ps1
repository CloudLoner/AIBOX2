# AIBOX 统一 ESP-IDF 环境入口（所有开发依赖自包含在 deps/）
# 用法（需在当前会话 dot-source）：. .\scripts\env.ps1

$script:AiboxRoot = Split-Path -Parent $PSScriptRoot
$env:IDF_PATH = Join-Path $script:AiboxRoot "deps\esp-idf"
$env:IDF_TOOLS_PATH = Join-Path $script:AiboxRoot "deps\espressif"

$exportScript = Join-Path $env:IDF_PATH "export.ps1"
if (-not (Test-Path -LiteralPath $exportScript)) {
    throw "ESP-IDF not found at $env:IDF_PATH"
}

. $exportScript
