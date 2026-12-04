# FenderScaleAssistant

目标是在 Windows 版 Studio Pro 的原生 Note Editor 中实现类似 Cubase Scale Assistant 的音阶助理：指定调式后，可独立开关背景网格与琴键音阶提示跟随调式，同时保持 `Snap to Scale = Off`，完整支持鼠标绘制、拖拽输入调外音阶。

本机 **Studio Pro 8.2.0 Build 114903（x64）** 已完成静态逆向、只读探针、用户 Skin 实验、原生单音高 Hook 验证，并基于验证结果实现了可长期加载的原生 CCL 扩展（`native/` + `extension/`）。

- [可行性结论与下一步实验](research/feasibility.md)
- [本机安装、包格式、资源位置与哈希](research/host-analysis.md)
- [参考项目、固定提交与源码位置](research/references.md)
- [Windows 实测、状态差分与原生键图对照](research/runtime-analysis.md)
- [原生琴键与背景行 Hook 验证](research/hook-validation.md)

## 原生音阶助理实现

### 工作原理

静态反汇编确认，Studio Pro 8.2.0 Build 114903 的背景行绘制（`0x10D2650`）与琴键绘制（`0x111EB10`）均从 `PitchScaleModel + 0xF8` 读取音阶对象（`+0x38` 主音、`+0x3C` 12 位音阶掩码、`+0x40` `snap` 标志、`+0x41` `In Scale` 折叠标志）：

- **默认关闭、按需开关**：`Scale Guide` 与 `Light Piano Roll` 均默认关闭（保留 Studio Pro 原生排布与深色主题，不打扰习惯原生半音排布的用户）。在 Note Editor 左侧检查器 `Scale` 下方提供原生复选框（`Scale Guide` / `Root Marker` / `Light Piano Roll`），顶部 **Scale 面板** 提供同步的原生 `<Toggle>` 开关，并支持菜单与自定义快捷键。
- **背景网格跟随调式**：`native/src/scale_hooks.cpp` 通过内联 Hook 拦截 `0x10D2650`。当 `Scale Guide` 开启且宿主处于 `All` + `Snap Off` 时，仅在本次同步绘制期间将 `PitchScaleModel + 0xF8` 指向栈上的影子拷贝（`snap = 1`），绘制结束即刻恢复原指针。宿主原生网格渲染会自动将调内音行高亮、调外音行压暗，并将八度分隔线移至主音。
- **琴键音阶与主音提示**：同步拦截 `0x111EB10`，在绘制期间同样提供 `snap = 1` 的栈上影子音阶对象，让左侧钢琴琴键绘制原生蓝色调内音阶标记条，并可独立开关主音左侧高亮条（`KeyboardRenderer + 0xF7`）。
- **旧版 Cubase 风格浅色钢琴卷帘**：同步拦截 `MusicTimeLine::drawBackground`（`0x10BC280`）与 `TimeLineView::drawVerticalGrid`（`0x10E12A0`，按运行时捕获的 `MusicTimeLine` vtable 严格过滤，不影响编曲视图与力度轨）。开启 `Light Piano Roll` 后，在同步绘制期间将 52 字节调色板替换为 Cubase 风格柔和浅灰/白行底色（`#E6E6E6` / `#CECECE`）、清晰水平音高/八度分隔线与半透明黑垂直细分/拍/小节线；关闭即刻恢复原生深色主题。
- **无吸附鼠标输入调外音阶**：宿主原始 `MusicalScale` 对象全程不被改写，`Snap to Scale` 始终保持关闭，鼠标画笔点画、拖拽、微调、撤销、录音与播放均保持原生半音自由输入；主动勾选原生 `Snap to Scale` 时仍按原生逻辑吸附。
- **版本门控与安全卸载**：加载时校验宿主 `StringFileInfo\FileVersion == 8.2.0.114903` 及 6 处精确字节签名，不匹配则自动保持禁用；退出时恢复全部原始字节并停止监听线程。

### 目录结构

- `native/src/`：原生 x64 CCL 模块（`CCLModuleMain` / `CCLGetClassFactory`），实现内联 Hook、`FenderScaleAssistant.state` 文件变更监听、实时重绘与日志输出。
- `extension/`：Studio Pro 扩展清单、JS 服务与命令（`ScaleAssistant.js`）及 `MusicScalePanelContent` 原生面板 Skin Overlay（`skin/skin.xml`）。
- `build.py`：自动定位本机 Visual Studio x64 MSVC 工具链编译 `FenderScaleAssistant.dll` 并打包 `fenderscaleassistant.package` 到 `dist/fenderscaleassistant.scaleassistant/`。
- `scripts/install.ps1`、`scripts/uninstall.ps1`：安全安装至 `%APPDATA%\Fender\Studio Pro 8\Extensions\` 与完整卸载回滚。

### 安装与使用

> **适用版本**：Windows x64 版 **Fender Studio Pro 8.2.0 Build 114903**。若宿主版本或内存签名不匹配，扩展会自动保持禁用，不会改写宿主代码。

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

2. 保存工程并退出 Studio Pro 8，运行安装脚本：

```powershell
.\scripts\install.ps1
```

3. 卸载回滚：退出 Studio Pro 8 后运行 `.\scripts\uninstall.ps1`（加 `-PurgeState` 可同时清理状态与日志）。

#### 使用方法

1. 启动 Studio Pro 8，打开任意 MIDI Part 的钢琴卷帘（Piano View）：
   - 在左侧检查器或顶部 **Scale 面板** 选择主音与调式（例如 `D Major`），**保持宿主原生 `Snap to Scale` 关闭**。
   - 默认状态下 `Scale Guide` 与 `Light Piano Roll` 均为关闭，保持原生排布与深色主题；可通过以下任一方式随时开关（状态双向实时同步）：
     - Note Editor **左侧检查器** `Scale` 下方的 **Scale Guide** / **Root Marker** / **Light Piano Roll** 复选框；
     - 顶部 **Scale 面板** 的 **Scale Assistant → Follow Scale** / **Root Mark** / **Light Roll** 开关；
     - Note Editor **操作 → Scripts** 菜单或 **键盘快捷键**（`Musical Functions` 分类）中的 `Scale Assistant: Toggle Scale Guide` / `Toggle Root Mark` / `Toggle Light Piano Roll` / `Refresh View`。
   - 在关闭宿主原生 `Snap to Scale` 的情况下，直接用鼠标画笔或拖拽即可自由输入和微调调外音。
2. 诊断日志位于 `%APPDATA%\Fender\Studio Pro 8\FenderScaleAssistant.log`，状态文件位于 `FenderScaleAssistant.state`。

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
