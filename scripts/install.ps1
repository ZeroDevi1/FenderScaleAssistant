[CmdletBinding()]
param(
    [switch]$Force,
    [Alias("DisableLog")]
    [switch]$NoLog,
    [switch]$KeepLegacy
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$extId = "studioonemodframework.core"
$legacyExtId = "fenderscaleassistant.scaleassistant"
$srcDir = Join-Path $repoRoot "dist\$extId"
$dllPath = Join-Path $srcDir "plugins\win_x64\StudioOneModFramework.dll"
$pkgPath = Join-Path $srcDir "scripts\studioonemodframework.package"

if (-not (Test-Path $dllPath) -or -not (Test-Path $pkgPath)) {
    throw "未找到完整构建产物，请先在工作区根目录运行: python .\build.py"
}

$running = Get-Process -Name "Studio Pro" -ErrorAction SilentlyContinue
if ($running -and -not $Force) {
    throw "检测到 Studio Pro 正在运行 (PID: $($running.Id -join ', '))。请先保存工程并退出 Studio Pro 后再安装，或使用 -Force 强制覆盖。"
}

$targetRoot = Join-Path $env:APPDATA "Fender\Studio Pro 8\Extensions"
$targetDir = Join-Path $targetRoot $extId
$legacyDir = Join-Path $targetRoot $legacyExtId
New-Item -ItemType Directory -Path $targetRoot -Force | Out-Null

# 自动清理旧版 FenderScaleAssistant 扩展目录，避免 Skin Overlay 与 Native Hook 双重加载冲突
if ((Test-Path $legacyDir) -and -not $KeepLegacy) {
    Remove-Item -Path $legacyDir -Recurse -Force
    Write-Host "[migrate] 已移除旧版扩展目录以避免冲突: $legacyDir（你的旧偏好设置将在首次启动时自动迁移）" -ForegroundColor Yellow
}

if (Test-Path $targetDir) {
    Remove-Item -Path $targetDir -Recurse -Force
}

Copy-Item -Path $srcDir -Destination $targetDir -Recurse -Force

$disableLogMarker = Join-Path $targetDir "disable_log"
if ($NoLog) {
    Set-Content -Path $disableLogMarker -Value "1" -Encoding ASCII -NoNewline
} elseif (Test-Path $disableLogMarker) {
    Remove-Item -Path $disableLogMarker -Force
}

Write-Host "[ok] 已安装 Studio One Mod Framework 至: $targetDir" -ForegroundColor Green
if ($NoLog) {
    Write-Host "[ok] 已关闭原生诊断日志输出（Release 零日志 I/O 模式；临时排错可设置环境变量 SOMF_ENABLE_LOG=1）。" -ForegroundColor Cyan
} else {
    Write-Host "[info] 诊断日志与 Mod 健康报告: $env:APPDATA\Fender\Studio Pro 8\StudioOneModFramework.log / .health.json" -ForegroundColor DarkGray
    Write-Host "       如需关闭日志以保证最佳性能，请运行: .\scripts\install.ps1 -NoLog" -ForegroundColor DarkGray
}
Write-Host "下一步："
Write-Host "  1. 启动 Studio Pro 8，打开任意 MIDI Part 的钢琴卷帘 (Piano View)。"
Write-Host "  2. 左侧检查器 / 顶部 Scale 面板控制音阶助理；和弦轨点击原生「和弦选择器」体验 5 标签色彩和声工作台。"
Write-Host "  3. 选项 -> 常规 -> 外观 选择浅色钢琴卷帘；选项 -> 高级 -> 编辑 -> Studio One Mod 框架 配置变速锚定、音级格式与插件自动图钉。"
