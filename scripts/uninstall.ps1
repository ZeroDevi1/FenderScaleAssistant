[CmdletBinding()]
param(
    [switch]$Force,
    [switch]$PurgeState
)

$ErrorActionPreference = "Stop"

$running = Get-Process -Name "Studio Pro" -ErrorAction SilentlyContinue
if ($running -and -not $Force) {
    throw "检测到 Studio Pro 正在运行 (PID: $($running.Id -join ', '))。请先退出 Studio Pro 后再卸载，或使用 -Force 强制继续。"
}

$settingsRoot = Join-Path $env:APPDATA "Fender\Studio Pro 8"
$extIds = @("studioonemodframework.core", "fenderscaleassistant.scaleassistant")
foreach ($id in $extIds) {
    $dir = Join-Path $settingsRoot "Extensions\$id"
    if (Test-Path $dir) {
        Remove-Item -Path $dir -Recurse -Force
        Write-Host "[ok] 已移除扩展目录: $dir" -ForegroundColor Green
    }
}

if ($PurgeState) {
    foreach ($name in @(
        "StudioOneModFramework.state",
        "StudioOneModFramework.log",
        "StudioOneModFramework.health.json",
        "StudioOneModFramework.nolog",
        "FenderScaleAssistant.state",
        "FenderScaleAssistant.log",
        "FenderScaleAssistant.nolog"
    )) {
        $p = Join-Path $settingsRoot $name
        if (Test-Path $p) {
            Remove-Item -Path $p -Force
            Write-Host "[ok] 已清理: $p" -ForegroundColor DarkGray
        }
    }
}

Write-Host "[done] 卸载完成，重启 Studio Pro 8 即可恢复原生状态。" -ForegroundColor Cyan
