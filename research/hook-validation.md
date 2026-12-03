# Studio Pro 8.2.0 Build 114903 · 原生 Hook 实机验证

2026-12-03，北京时间。Windows x64。本次只打开 `FenderScaleProbe-Scratch.song`，保留宿主 C Major、全部半音和 `Snap to Scale = Off`。临时 Hook 将 MIDI 65（F3）作为单音高改色样本。所得结论适用于当前 build 和 Piano View。

## 琴键 Hook

`Studio Pro.exe+0x111EB10` 在窗口线程上被调用，返回地址为 `0x10B9C6B`。白键和黑键的两次渲染遍历分别命中 `0x111EF6E`、`0x111F06E`。两处都把 `MIDI Pitch % 12` 用作固定十二项表的索引。该表的 RVA 是 `0x18A5C28`，值为 `[0,1,0,1,0,0,1,0,1,0,1,0]`。

使用窗口线程上的硬件执行断点，只在 MIDI 65 的两处绘制比较中把临时索引从 5 改为 1。两处各记录 5 次覆盖。像素 `(181,784)` 从 `(255,255,255)` 变成 `(43,48,51)`，移除断点并重绘后回到 `(255,255,255)`。对 1799 × 978 截图的 F3 键区域 `(161,779)–(223,790)` 比较，基线和恢复图的像素差为 0。这个实验确认宿主原生琴键能按单个 MIDI Pitch 改用另一类键图。[基线](../probe/reports/hook-114903-keyboard-before.png) · [启用](../probe/reports/hook-114903-keyboard-enabled.png) · [恢复](../probe/reports/hook-114903-keyboard-restored.png)

## 背景行 Hook

`Studio Pro.exe+0x10D2650` 在同一窗口线程命中，返回地址为 `0x10BC347`。`0x10D2924` 给 F3 查到固定表索引 5。`0x10D2976` 给同一个 MIDI Pitch 返回填充标志 1，并给出 `0,124,1200,132` 的逻辑矩形。`0x10D298B` 随后执行该行的填充调用。

只在 F3 的填充分支临时将标志置 0，共 4 次。网格比较区 `(230,697)–(1063,872)` 中，6,648 个变化像素全部落在 F3 附近的 10 像素高条带。像素 `(450,784)` 从 `(42,46,50)` 变成 `(35,37,39)`。分离并重绘后，整个网格比较区与背景 Hook 前一致。该结果确认背景行可在 Snap 关闭时单独控制。[启用](../probe/reports/hook-114903-grid-enabled.png) · [恢复](../probe/reports/hook-114903-grid-restored.png)

## 两处同时启用时的原生输入

两处 Hook 同时启用时，在 C Major、Snap Off 下用原生画笔写入了调外音。检查器显示 `F#3`，保留了 MIDI 66。绘入这轮的调用记录包含琴键两处分支各 8 次覆盖，以及背景分支 5 次覆盖。原生拖拽尚未得到有效结果。通过后台 GUI 向同一个事件发送拖拽时，Hook 开启和关闭两组的检查器音高均保持 `F#3`。这次对照无法判定可交付实现的拖拽表现。[启用期间画入](../probe/reports/hook-114903-combined-paint.png) · [音高检查器](../probe/reports/hook-114903-input-inspector.png) · [断点命中与恢复记录](../probe/reports/hook-114903-traces.json)

## 回滚和余项

硬件断点限于窗口线程，并在每轮结束时恢复调试寄存器、分离调试器及核对分离状态。通过原生 UI 重绘验证恢复画面。工程关闭时舍弃临时输入，退出本轮启动的 Studio Pro。关闭前后测试工程 SHA-256 相同，为 `30b7d68548ba9700028c42175015246667a061996e8e2c5654a9ccd77e1d51d2`。宿主 EXE 哈希仍与 [Build 114903 的基线](host-analysis.md#文件与资源身份) 一致。调试器操作与恢复依据见 [Microsoft Win32 调试 API](https://learn.microsoft.com/en-us/windows/win32/debug/debugging-functions)。

原生琴键与背景行的单音高渲染 Hook **可行**。本次以硬件断点临时覆写寄存器验证因果关系。还需验证长期加载的原生模块、完整 D Major 分类、主音和几何表现，以及输入、拖拽、录音、播放、保存和卸载的完整回归。
