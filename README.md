# FenderScaleAssistant

目标是在 Windows 版 Studio Pro 的原生 Note Editor 中按独立参考音阶标记琴键与背景，并保留全部半音的原生编辑行为。本机 **Studio Pro 8.2.0 Build 114903（x64）** 已完成只读探针、用户 Skin 实验及原生 Hook 验证。实机确认能在 Snap 关闭时单独改变 F3 的琴键和背景行。

- [可行性结论与下一步实验](research/feasibility.md)
- [本机安装、包格式、资源位置与哈希](research/host-analysis.md)
- [参考项目、固定提交与源码位置](research/references.md)
- [Windows 实测、状态差分与原生键图对照](research/runtime-analysis.md)
- [原生琴键与背景行 Hook 验证](research/hook-validation.md)

## 脚本探针归档

`Fender Scale Probe` 和 `Fender Scale Skin Probe` 已从本机 Studio Pro 的用户扩展目录移除。以下源码和记录用于复现早期实验。后续开发采用 [Native Hook 路线](research/feasibility.md#windows-原生路线和最小实验)。

`probe/scripts/FenderScaleProbe.js` 注册 `MusicEdit` 类型的 EditTask。它捕获编辑上下文、当前 Part、两个可读取的音阶对象、`Host` 入口、应用主窗口及本机 Skin 声明的活动 `MusicEditor` 控制器 URL。对候选的 Scale、Pitch Visibility、键盘和重绘对象，输出有限的原型链、属性签名和明确允许的简单状态。候选 Getter 保持未调用。当前前台窗口与实际内部 `VerticalScale` / `TimeLineView` 实例是否可访问仍待确认。

探针仅查询 0–11 的绝对 pitch class，并在 `$USERCONTENT` 写入 `FenderScaleProbe-*.json`。成功时无弹窗，写入失败时在 Studio Pro 的 Messages 视图显示简短状态。JSON 中 `read-error` 表示已知读取抛错，`parent-unavailable` 表示上游对象不可用，`outside-reflected-surface` 表示在有限的反射范围内找不到 descriptor。报告不遍历工程或音符内容。

## 复现历史实验

在当前工作区运行以下命令。构建脚本使用 Python 标准库。

```powershell
python .\probe\build.py
```

将生成 `dist\fenderscaleassistant.probe\`，包含两份扩展 manifest 和一个 `scripts\fenderscaleprobe.package`。构建只写入工作区。内层 `.package` 使用该宿主随附宏扩展也使用的 ZIP 格式。

### 安装、验证与回滚

已在本机 Build 114903 通过用户扩展目录加载，并验证音阶读取。复现实验时，安装和重启需先获用户确认。

另用 `python .\probe\build.py --skin-experiment` 构建 `dist\fenderscaleassistant.skinprobe\`。该包用于原生 Form 和键图对照，移除该包并重启后已确认原生琴键恢复。

1. 保存现有工作并正常退出 Studio Pro。
2. 将生成的 `fenderscaleassistant.probe` 目录放入 `%APPDATA%\Fender\Studio Pro 8\Extensions`，前提是目标目录同名扩展不存在。使用正常扩展扫描流程。如果宿主拒绝加载，记录错误并结束该次尝试。
3. 启动 Studio Pro，在独立测试工程创建并选中 MIDI Part，打开 Piano View。
4. 在 Note Editor 的 **操作** 菜单执行 `Fender Scale Probe`。在 **Options → Locations → User Data** 显示的目录查看 JSON。按[采样步骤](research/runtime-analysis.md#采样步骤)取得 C Major 和 D Major 快照。
5. 退出 Studio Pro，将 `Extensions` 中的 `fenderscaleassistant.probe` 目录移回工作区，再启动并确认命令消失。报告可留作前后对照。
