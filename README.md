# FenderScaleAssistant

目标是在 Windows 版 Studio Pro 的原生 Note Editor 中实现类似 Cubase Scale Assistant 的音阶助理：指定调式后，可独立开关背景网格与琴键音阶提示跟随调式，同时保持 `Snap to Scale = Off`，完整支持鼠标绘制、拖拽输入调外音阶。

本机 **Studio Pro 8.2.0 Build 114903（x64）** 已完成静态逆向、只读探针、用户 Skin 实验、原生单音高 Hook 验证，并基于验证结果实现了可长期加载的原生 CCL 扩展（`native/` + `extension/`）。

- [可行性结论与下一步实验](research/feasibility.md)
- [本机安装、包格式、资源位置与哈希](research/host-analysis.md)
- [参考项目、固定提交与源码位置](research/references.md)
- [Windows 实测、状态差分与原生键图对照](research/runtime-analysis.md)
- [原生琴键与背景行 Hook 验证](research/hook-validation.md)
- [后续开发计划与逆向设计备忘](research/roadmap.md)
- [开发规范与踩坑记录（维护手册）](research/dev-guide.md)

## 原生音阶助理实现

### 工作原理

静态反汇编确认，Studio Pro 8.2.0 Build 114903 的背景行绘制（`0x10D2650`）与琴键绘制（`0x111EB10`）均从 `PitchScaleModel + 0xF8` 读取音阶对象（`+0x38` 主音、`+0x3C` 12 位音阶掩码、`+0x40` `snap` 标志、`+0x41` `In Scale` 折叠标志）：

- **默认关闭、按需开关与中英本地化统一**：`跟随调式`、`主音标记`、`调外音警示`、`琴键音级` 与浅色钢琴卷帘均默认关闭（保留 Studio Pro 原生排布与深色主题）。所有 Overlay 界面自动跟随 Studio Pro 界面语言（简体中文 / 英文），复用了宿主官方中文词条消除中英混排。
- **背景网格与琴键跟随参考音阶**：`native/src/scale_hooks.cpp` 拦截 `0x10D2650` 与 `0x111EB10`，仅在同步绘制期间将 `PitchScaleModel + 0xF8` 指向栈上的影子拷贝（`snap = 1`），绘制结束即刻恢复原指针。支持三种参考音阶来源：**宿主调式**、**锁定独立音阶**（12 根音 × 16 种常用调式，不改写宿主工程调号）以及 **跟随和弦轨**（拦截 `EditorChords::updateShowCursorChord` `0x105BBF0` 实时解析当前光标和弦并映射推荐调式）。
- **独立主音标记与琴键首调音级**：`主音标记`（`KeyboardRenderer + 0xF7`）可独立于 `跟随调式` 开关；开启 **琴键音级** 后在 `DetourDrawKeyboard` 尾部调用宿主原生 `getKeyRect` 与 `drawKeyLabel`（`0x111DD70`）为白键与黑键绘制调内音级（支持 **数字 `1 2 3 4 5 6 7`** 与 **罗马数字 `I II III IV V VI VII`** 两种格式，并自动避让 `C1..C8` 标号）。
- **调外音视觉警示（保持自由输入）**：拦截 `MusicEventRenderer::computeNoteColors`（`0x10F1010`，按 `MusicEventRenderer` vtable `0x18A2D80` 严格过滤，不影响鼓编辑器）。在保持 `Snap to Scale = Off` 的前提下，调内音保留宿主原生力度/事件/音高着色，调外音自动叠加高辨识度暖红警示色与边框（适配深浅主题、选中态与静音态）。
- **钢琴卷帘浅色主题预置（位于「选项 → 常规 → 外观」）**：拦截 `MusicTimeLine::drawBackground`（`0x10BC280`）、`TimeLineView::drawVerticalGrid`（`0x10E12A0`）与 `TimeLineView::updateCursorColor`（`0x1045D20`），提供 **默认深色 / Cubase 浅灰 / 护眼暖灰 / 高对比浅色** 四档预设，浅色模式下同步切换深炭黑播放线与深色小节线。
- **变速保持播放线小节位置与插件自动图钉（位于「选项 → 高级 → 编辑」）**：
  - 拦截 `Transport::paramChanged`（`0xD47690`）的 `tempo (0x7E)` 与 `tapTempo (0x7F)` 分支，停止状态变速前后按 `format = 2`（音乐拍子）锚定并还原播放线位置（播放中不干预以防跳音）。
  - 拦截 `PlugInEditorController::createEditorView`（`0x0CD00C0`）并配合工程恢复（`0x091C7C0`）与选轨跟随（`0x091E8A0`）守卫，顺应宿主 `cclgui.dll` 原生 `PopupFrameItem::setPinned`（`0x25FA10`）机制，提供 **关闭 / 仅乐器 / 乐器与效果器** 三档默认独立窗口开关，支持多音源并排对比且保留手动取消图钉能力。
- **原生和弦选择器与色彩和声工作台（直接融合进和弦轨 `Engine/ChordInspectorContent` & `Engine/ChordSelector`）**：
  - 不另建割裂的外部浮窗，100% 复用 Studio Pro 原生 CCL 控件、样式体系、实时键盘预览与原生和弦试听，将原生「和弦选择器」扩展至 `600×400`，在底部工具栏无缝新增 **编辑 / 列表 / 邻近 / 五度圈 / 色彩** 五个原生下划线标签与 **自动→** 开关：
  - **编辑**：保留 Studio Pro 原生五度半圆根音盘、和弦类型、延伸音、低音与原生 AI 推荐（`✦`）。
  - **列表**：对齐 Cubase 16 的 24 行紧凑可滚动色块胶囊列表（`<ScrollView>`，左侧 6 色实心胶囊直显亲密度与冷暖层级），提供 **跨 24 调终止式（全部韵律 / 全止 / 变格 / 半止 / 蓝调）**、**精确共同音（12-bit 共同音名与声部平滑度）**、**流行爵士** 与 **色彩进行（明朗 / 深邃 / 增张 / 释放）** 四套算法及 **自然 / 丰富** 复杂度切换；开启 **自动→** 后写入即自动步进至下一个和弦事件。
  - **邻近**：对齐 Cubase 16 的 4 层同心椭圆弧卡片雷达（26 枚带底部彩色三角指针的卡片节点 + 蓝色原点卡片），支持 **和声距离（Cubase 扩散）** 与 **色彩极坐标（极径=空间张力内低外高 · 极角=色彩冷暖左冷右暖）** 双视角及顶部图形化色点图例。
  - **五度圈**：360° 真圆双环五度循环（外圈 12 大调 + 亮绿功能标 / 内圈 12 关系小调 + 暖橙功能标），右侧配套声部变形（三和弦 / 七和弦 / 九和弦 / 挂留）、原生矢量箭头旋转、**大小调联动动态罗马级数（`I–vii°` ↔ `i–bVII`）** 7 顺阶速选及单行可点击 **推算音阶一键同步条**。
  - **色彩（色彩和声工作台）**：参考华萃康《色彩和声》理论与 `colorharmony.cn` 量化模型，左侧以极简图形色带呈现当前和弦的 **和谐 / 张力 / 冷暖（冷蓝↔暖橙双极量表）**，并提供 **3 枚可点击推算音阶按钮**（支持双和弦上下文推算，如 `C7 + D7` 自动推算 `G 旋律小调`，点击即可锁定至音阶助理高亮钢琴卷帘）；右侧配备 **明朗 / 深邃 / 增张 / 释放** 四走向 **4×3 极简原生和弦垫**（居中大号和弦名 + 底部 6 档细色标，按 12-bit 音高集合去重）。
- **无吸附鼠标输入调外音阶**：宿主原始 `MusicalScale` 对象全程不被改写，`Snap to Scale` 始终保持关闭，鼠标画笔点画、拖拽、微调、撤销、录音与播放均保持原生半音自由输入；主动勾选原生 `Snap to Scale` 时仍按原生逻辑吸附。
- **字节码驱动激活与安全降级**：加载时不再硬性拦截宿主版本号，而是以 `8.2.0.114903` 为基线快速路径，遇到其他宿主小版本时自动在 `Studio Pro.exe` 与 `cclgui.dll` 的 `.text` 段执行**全局唯一掩码字节码（AOB）扫描**，并动态解析 `MusicTimeLine` / `MusicEventTheme` 虚表与 `WindowManager` / `PopupFrameItem`（零硬编码数据 RVA）。7 个功能组各自独立校验、独立激活——任意字节码不匹配或存在歧义的功能组均直接跳过不注入；退出时恢复全部原始字节并停止监听线程。

### 目录结构

- `native/src/`：原生 x64 CCL 模块（`CCLModuleMain` / `CCLGetClassFactory`），实现内联 Hook、`FenderScaleAssistant.state` 文件变更监听、实时重绘与日志输出。
- `extension/`：Studio Pro 扩展清单、JS 服务与命令（`ScaleAssistant.js`）及 `MusicScalePanelContent` 原生面板 Skin Overlay（`skin/skin.xml`）。
- `build.py`：自动定位本机 Visual Studio x64 MSVC 工具链编译 `FenderScaleAssistant.dll` 并打包 `fenderscaleassistant.package` 到 `dist/fenderscaleassistant.scaleassistant/`。
- `scripts/install.ps1`、`scripts/uninstall.ps1`：安全安装至 `%APPDATA%\Fender\Studio Pro 8\Extensions\` 与完整卸载回滚。

### 安装与使用

> **适用版本**：基线实测于 Windows x64 **Fender Studio Pro 8.2.0 Build 114903**，加载时放宽版本号限制并按各功能组唯一字节码（AOB）动态匹配；若某功能组在目标宿主版本中字节码不匹配，该功能组自动跳过不注入，不会改写宿主代码。

#### 方式一：下载 Release 压缩包手动安装（无需编译环境）

1. 保存当前工程并**完全退出 Studio Pro 8**。
2. 前往本仓库 **GitHub Releases** 页面下载最新压缩包 `FenderScaleAssistant-<version>-win64-StudioPro-8.2.0.114903.zip` 并解压。
3. 打开 Windows 文件资源管理器地址栏，输入以下路径并回车（若 `Extensions` 目录不存在可手动新建）：

```text
%APPDATA%\Fender\Studio Pro 8\Extensions
```

4. 将解压得到的整个 `fenderscaleassistant.scaleassistant` 文件夹复制进上述 `Extensions` 目录，确认目录结构如下：

```text
%APPDATA%\Fender\Studio Pro 8\Extensions\fenderscaleassistant.scaleassistant\
├─ installdata.xml
├─ metainfo.xml
├─ plugins\win_x64\FenderScaleAssistant.dll
└─ scripts\fenderscaleassistant.package
```

5. 重新启动 Studio Pro 8 即可生效。

> **手动卸载**：退出 Studio Pro 8，删除 `%APPDATA%\Fender\Studio Pro 8\Extensions\fenderscaleassistant.scaleassistant` 文件夹；如需同时清除偏好与日志，可一并删除 `%APPDATA%\Fender\Studio Pro 8\FenderScaleAssistant.state` 和 `FenderScaleAssistant.log`。

#### 方式二：从源码编译并安装

需要 Windows x64、Python 3 与 Visual Studio C++ x64 工具链（`vcvars64.bat`）：

1. 在工作区根目录执行构建（加 `--release-zip v0.1.0` 可同时在 `dist/` 生成发布用 ZIP）：

```powershell
python .\build.py
```

2. 保存工程并退出 Studio Pro 8，运行安装脚本（Release 日常使用建议加 `-NoLog` 关闭诊断日志输出以消除磁盘 I/O 开销）：

```powershell
# 日常高性能安装（关闭日志）
.\scripts\install.ps1 -NoLog

# 调试安装（启用日志输出）
.\scripts\install.ps1
```

3. 卸载回滚：退出 Studio Pro 8 后运行 `.\scripts\uninstall.ps1`（加 `-PurgeState` 可同时清理状态与日志）。

#### 使用方法

1. 启动 Studio Pro 8，打开任意 MIDI Part 的钢琴卷帘（Piano View）：
   - 在左侧检查器或顶部 **Scale 面板** 选择主音与调式（例如 `D Major`），**保持宿主原生 `吸附到音阶` 关闭**。
   - **音阶助理开关**：默认关闭，可在 Note Editor 左侧检查器 `音阶` 下方或顶部 **Scale 面板** 独立开关 **跟随调式**、**主音标记**、**调外音警示**、**琴键音级**，并在 **参考来源** 下拉框中切换 **宿主调式 / 锁定音阶 / 跟随和弦轨**（对应命令亦可绑定至 `Musical Functions` 快捷键）。
   - **钢琴卷帘浅色主题**：打开 **Studio Pro → 选项 → 常规 → 外观**，在「乐谱」主题下方直接切换 **钢琴卷帘：默认深色 / Cubase 浅灰 / 护眼暖灰 / 高对比浅色**（即时生效；也可通过 `Scale Assistant: Toggle Light Piano Roll` 快捷键一键切换深浅）。
   - **变速锚定、音级格式与插件自动图钉**：在 **Studio Pro → 选项 → 高级 → 编辑 → 音阶助理与走带增强** 中可开关变速锚定小节、切换琴键音级格式（`1 2 3 4 5 6 7` / `I II III IV V VI VII`），以及配置 **插件默认独立窗口：关闭 / 仅乐器 / 乐器与效果器**。
   - **和弦轨原生和弦选择器与色彩和声工作台**：双击和弦轨上任意和弦事件（或在左下角检查器点击原生 **和弦选择器**），在弹窗底栏无缝切换 **编辑 / 列表 / 邻近 / 五度圈 / 色彩** 五个标签；点击任意推荐和弦或色彩和弦垫即可直接写入当前和弦轨事件并触发原生试听，开启 **自动→** 可连续点选快速编配整段进行，在 **色彩** 或 **五度圈** 标签页点击推荐音阶即可一键锁定给钢琴卷帘高亮。
   - 在关闭宿主原生 `吸附到音阶` 的情况下，直接用鼠标画笔或拖拽即可自由输入和微调调外音。
2. 诊断日志位于 `%APPDATA%\Fender\Studio Pro 8\FenderScaleAssistant.log`，状态文件位于 `FenderScaleAssistant.state`。通过 Release ZIP 或 `.\scripts\install.ps1 -NoLog` 安装时默认关闭日志输出（扩展目录内含 `disable_log` 标记）；需要排错时删除该标记文件或设置环境变量 `FSA_ENABLE_LOG=1` 即可临时重新开启。

## 后续开发计划

详细设计方案与已核实的 Build 114903 静态逆向线索见 [后续开发计划与逆向设计备忘](research/roadmap.md)，主要规划如下：

- **后续演进（和弦轨深度增强与多版本实测）**：
  - 在后续 Studio Pro 8.x 小版本更新中持续验证 AOB 特征码覆盖率与结构偏移稳定性。
  - 按实测反馈持续细化 Chord Assistant 的声部进行模板、MIDI 键盘实时输入联动与视觉细节。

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
