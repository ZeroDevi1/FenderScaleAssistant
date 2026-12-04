[CmdletBinding()]
param(
    [switch]$PurgeState,
    [switch]$Force
)

$ErrorActionPreference = "Stop"

$running = Get-Process -Name "Studio Pro" -ErrorAction SilentlyContinue
if ($running -and -not $Force) {
    throw "检测到 Studio Pro 正在运行 (PID: $($running.Id -join ', '))。请先退出 Studio Pro 后再卸载，以确保 DLL 完整解除加载。"
}

$settingsDir = Join-Path $env:APPDATA "Fender\Studio Pro 8"
$targetDir = Join-Path $settingsDir "Extensions\fenderscaleassistant.scaleassistant"

if (Test-Path $targetDir) {
    Remove-Item -Path $targetDir -Recurse -Force
    Write-Host "[ok] 已移除扩展目录: $targetDir" -ForegroundColor Green
} else {
    Write-Host "[info] 未发现已安装的扩展目录: $targetDir"
}

if ($PurgeState) {
    foreach ($file in @("FenderScaleAssistant.state", "FenderScaleAssistant.log")) {
        $p = Join-Path $settingsDir $file
        if (Test-Path $p) {
            Remove-Item -Path $p -Force
            Write-Host "[ok] 已清理: $p"
        }
    }
}
