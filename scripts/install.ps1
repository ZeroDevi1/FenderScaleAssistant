[CmdletBinding()]
param(
    [switch]$Force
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

Write-Host "[ok] 已安装 Fender Scale Assistant 至: $targetDir" -ForegroundColor Green
Write-Host "下一步："
Write-Host "  1. 启动 Studio Pro 8，打开任意 MIDI Part 的钢琴卷帘 (Piano View)。"
Write-Host "  2. 在左侧检查器或顶部 Scale 面板指定调式（如 D Major），保持宿主原生 吸附到音阶 关闭。"
Write-Host "  3. 音阶引导默认关闭，按需勾选左侧检查器 '跟随调式' / '主音标记'；钢琴卷帘浅色主题在 选项 -> 常规 -> 外观 中选择；变速保持播放线小节在 选项 -> 高级 -> 编辑 中设置。"
Write-Host "  4. 日志位置: $env:APPDATA\Fender\Studio Pro 8\FenderScaleAssistant.log"
