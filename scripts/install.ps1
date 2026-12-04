[CmdletBinding()]
param(
    [switch]$Force,
    [Alias("DisableLog")]
    [switch]$NoLog
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$extId = "fenderscaleassistant.scaleassistant"
$srcDir = Join-Path $repoRoot "dist\$extId"
$dllPath = Join-Path $srcDir "plugins\win_x64\FenderScaleAssistant.dll"
$pkgPath = Join-Path $srcDir "scripts\fenderscaleassistant.package"

if (-not (Test-Path $dllPath) -or -not (Test-Path $pkgPath)) {
    throw "未找到完整构建产物，请先在工作区根目录运行: python .\build.py"
}

$running = Get-Process -Name "Studio Pro" -ErrorAction SilentlyContinue
if ($running -and -not $Force) {
    throw "检测到 Studio Pro 正在运行 (PID: $($running.Id -join ', '))。请先保存工程并退出 Studio Pro 后再安装，或使用 -Force 强制覆盖。"
}

$targetRoot = Join-Path $env:APPDATA "Fender\Studio Pro 8\Extensions"
$targetDir = Join-Path $targetRoot $extId
New-Item -ItemType Directory -Path $targetRoot -Force | Out-Null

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

Write-Host "[ok] 已安装 Fender Scale Assistant 至: $targetDir" -ForegroundColor Green
if ($NoLog) {
    Write-Host "[ok] 已关闭原生诊断日志输出（Release 零日志 I/O 模式；临时排错可设置环境变量 FSA_ENABLE_LOG=1）。" -ForegroundColor Cyan
} else {
    Write-Host "[info] 诊断日志已启用: $env:APPDATA\Fender\Studio Pro 8\FenderScaleAssistant.log" -ForegroundColor DarkGray
    Write-Host "       如需在 Release 阶段关闭日志以保证最佳性能，请运行: .\scripts\install.ps1 -NoLog" -ForegroundColor DarkGray
}
Write-Host "下一步："
Write-Host "  1. 启动 Studio Pro 8，打开任意 MIDI Part 的钢琴卷帘 (Piano View)。"
Write-Host "  2. 在左侧检查器或顶部 Scale 面板指定调式（如 D Major），保持宿主原生 吸附到音阶 关闭。"
Write-Host "  3. 音阶引导默认关闭，按需勾选左侧检查器 '跟随调式' / '主音标记' / '调外音警示' / '琴键音级'；钢琴卷帘浅色主题在 选项 -> 常规 -> 外观 中选择；变速锚定与插件自动图钉在 选项 -> 高级 -> 编辑 中设置。"
