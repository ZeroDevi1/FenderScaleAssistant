# Phase 2 · Windows 宿主实测

2026-12-03，Studio Pro `8.2.0.114903`（Windows x64）。探针通过 `%APPDATA%\Fender\Studio Pro 8\Extensions\fenderscaleassistant.probe` 的启动扫描加载。已安装的 `fenderscaleprobe.package` SHA-256 为 `8e8aa84815a53d93f0c22a54f58c78234f5061dace2fc6b7ed022d422878129d`，与工作区构建一致。

## 采样步骤

用 [FenderScaleProbe-Scratch.mid](../probe/reports/FenderScaleProbe-Scratch.mid) 创建独立测试工程，打开唯一 MIDI Part 的 Piano View 并选择一个现有音符。两次都保留完整琴键范围并关闭 `Snap to Scale`。第二次仅把 Note Editor 的 Root 从 C 改为 D，Scale 保持 Major，底部的工程调号显示保持 C。命令通过 Note Editor 工具栏的 **操作 → Fender Scale Probe** 执行。宿主把原始 JSON 写入 `C:\Users\demon\Documents\Studio Pro`，下表链接为工作区副本。

| 参考音阶 | 北京时间 | `context.editor.model.musicalScale.contains()` 返回的调内音高类 | 快照 |
| --- | --- | --- | --- |
| C Major | 15:36:47 | `[0, 2, 4, 5, 7, 9, 11]` | [C-major.json](../probe/reports/C-major.json) |
| D Major | 15:37:30 | `[1, 2, 4, 6, 7, 9, 11]` | [D-major.json](../probe/reports/D-major.json) |

- C 快照 SHA-256 为 `c14e3539bcdc1b9f649f57e52730a5decfe711e718153a85db7127d5d9780c72`。D 快照 SHA-256 为 `cb1d1b473de8e1c856a8b10fe2d4af7e77f57e1ca84954d339ed6a40c8997b19`。
- 两次均验证 `context.editor`、`environment`、`model`、`activeRegion` 及 `model.musicalScale` 是可取得的对象。`context.musicalScale` 在这一 `MusicEdit` 任务中为 `undefined`。`musicalScale` 的反射结果包含 `rootNote`、`hasInterval`、`isSnapped`、`setInterval` 和 `setIntervals`，本轮仅实际调用了 `contains()`。
- `Host.Objects.getObjectByUrl()` 对 Skin 中的活动 `MusicEditor` URL 返回对象。该对象通过 `in` 报告有 `findParameter`，尚未读取其调用签名或运行参数查询。`VerticalScale`、`TimeLineView` 和 `pitchVisibility` 未在这次反射范围内作为可确认成员出现。`Host.GUI.Desktop.getApplicationWindow()` 返回应用窗口对象。
- Native 包装对象会为未报告存在的候选名返回通用 Getter/Setter descriptor。快照里的 `descriptor-found` 与 `hasProperty: false` 同时出现时，不能据此认定该参数可读或可写。候选名区分大小写，PowerShell 读取时用 `ConvertFrom-Json -AsHashtable` 可以保留 `musicalScale` 与 `MusicalScale` 两项。

## Phase 3 · 音阶状态差分

在另行准备的 `FenderScaleProbe-Scratch.song` 中固定 Note Editor 为 D Major，工程调号显示为 C。0.2.0 探针通过 Skin 中同名的控制器读取参数。所有快照的 `model.musicalScale.rootNote` 为 `2`，`contains()` 返回 `[1,2,4,6,7,9,11]`。

| 实验（北京时间） | `MusicalScale` → `snap` | `MusicPitchScaleManager` → `pitchVisibility` | Note Color 配置值 | 可见变化 |
| --- | ---: | ---: | ---: | --- |
| [基线 15:48:15](../probe/reports/d-major-baseline.json) | 0 | 0（全部） | 2（力度） | [全部半音可见](../probe/reports/d-major-baseline.png)。 |
| [Snap 开启 15:48:37](../probe/reports/d-major-snap-on.json) | 1 | 0（全部） | 2（力度） | [原生背景对比和键边蓝色音阶标记变化](../probe/reports/d-major-snap-on.png)，琴键仍采用固定半音排列。 |
| [关闭 Snap，打开 Scale Panel 15:49:12](../probe/reports/d-major-scale-panel.json) | 0 | 0（全部） | 2（力度） | 原生提示恢复，面板显示当前 D Major 和可见性选项。 |
| [In Scale 15:49:45](../probe/reports/d-major-in-scale.json) | 0 | 1（音阶内） | 2（力度） | [琴键按选调折叠](../probe/reports/d-major-in-scale.png)。调外音的行无法用于直接输入。 |
| [恢复 All，Note Color 设为 Scale 15:50:16](../probe/reports/d-major-note-color-scale.json) | 0 | 0（全部） | 3（音阶） | [调内、调外音符分别变色](../probe/reports/d-major-note-color-scale.png)。键边标记和背景保持 Snap 关闭时的样式。 |

控制器实际读取路径为 `MusicEditor.find("MusicalScale").findParameter("rootNote" / "snap")` 和 `MusicEditor.find("MusicPitchScaleManager").findParameter("pitchVisibility")`。控制器自身的 `findParameter("MusicalScale/snap")` 与 `findParameter("MusicPitchScaleManager/pitchVisibility")` 均返回 `null`。Note Color 可从 `Application.Configuration.getValue("Editing.NoteColoring", "noteColoringScheme")` 读取。这些结果确认三个状态能分别变化。现有界面中的背景和键边提示仍随 Snap 开关切换。

**Chromatic Input 的宿主基线。** D Major、All、Snap Off 下，用画笔在测试 Part 的 F3 行写入短音符，再拖到明确标注的 C3 行。两次编辑均保留调外音。执行两次 Undo 后，新增音符从原生网格消失。最后将全局 Note Color 恢复到实验前的力度模式。[拖到 C3 的截图](../probe/reports/d-major-chromatic-drag.png)

**工程调号会传播到编辑器。** 从工程 C、编辑器 D Major 开始，只在底部调号选择器把工程改为 G。编辑器随即显示 G Major，探针读到 `rootNote = 7` 和 `[0,2,4,6,7,9,11]`，`snap = 0` 和 `pitchVisibility = 0`。原生 UI 能临时选不同于工程的参考音阶，工程调号变化会覆盖这个设置。实验在关闭测试工程时撤销。[画面](../probe/reports/project-g-editor-follows.png) · [G Major 快照](../probe/reports/project-g-editor-follows.json)

Minor 选择后的快照仍是 G Major，因此没有有效的 Major → Minor 差分。本轮也未单独验证切换 MIDI Part 或工程和弦轨时的音阶传播。

## Phase 4 · JavaScript 与 Skin 的原生渲染边界

1. 首轮主题自检窗口可显示，原生 Form 未出现标记。改用 `Host.GUI.Themes.loadTheme()` 持有主题，以自检 Form 替换验证规则生效。保留同一宿主进程，关闭并重开测试工程后，原生 Scale Panel 与琴键 Form 都显示了 `FSA` 标记。自检与原生实验使用同一份用户 Skin。[自检对照](../probe/reports/skin-own-overlay-positive.png) · [原生 Form 对照](../probe/reports/skin-native-forms-positive.png) · [实验 Skin](../probe/skin-experiment/scripts/skin/skin.xml)
2. 保持原生 `VerticalScale` 和 `pitchDataTarget`，把 `whitekey`、`blackkey`、`rootkey`、`scalekey` 换成高对比键图。黄、青两色证明原生琴键确实读取扩展提供的白键和黑键资源。探针同时报告 `Host.Interfaces` 未暴露 `IViewFactory`，活动控制器的 `find("VerticalScale")`、`find("TimeLineView")` 均未返回对象。该结果约束本次探测范围。测试包内层 `fenderscaleskinprobe.package` 的 SHA-256 为 `00bbd0c68ab6d20c0005aa72fc3b294f30f446113e679e195c4c7b8271875ff3`。[主题探针 JSON](../probe/reports/skin-theme-atlas.json)
3. 保持 All、Snap Off、滚动和缩放，仅将 Note Editor 参考音阶从 C Major 改成 D Major。1799 × 978 截图按左上角为原点和右下角不含边界取样。琴键区域 `(193,703)–(222,869)` 的 4,814 像素完全一致。中央网格取样 `(222,700)–(1066,871)` 的 144,324 像素也完全一致。F♯、C♯ 仍用黑键图，F、C 仍用白键图，D 无独立标记。[C Major、Snap Off](../probe/reports/skin-keys-c-major-all-snap-off.png) · [D Major、Snap Off](../probe/reports/skin-keys-d-major-all-snap-off.png)
4. 保持 D Major 与 All，只开启 Snap。相同琴键区域变化 200 像素，主要出现在键边提示。取空白网格 `(332,700)–(430,871)`，背景变化 7,039 像素。该对照确认背景和键边提示能够重绘。相对黑白键未按 D Major 重分类，关闭 Snap 时也没有单独的原生行提示。[D Major、Snap On](../probe/reports/skin-keys-d-major-all-snap-on.png)
5. 关闭宿主，将测试 Skin 从用户 Extensions 移回工作区，重启并重新打开测试工程。原生键图和键宽恢复，`FSA` 标记消失。结束测试后重新打开《淋过的大雨》，关闭测试工程时未保存其临时编辑。[回滚截图](../probe/reports/skin-rollback.png)
