# Phase 1 · Windows 宿主静态证据

## 安装与配置

| 项目 | 本机核对结果 |
| --- | --- |
| 安装目录 | `C:\Program Files\Fender\Studio Pro 8`。Windows 卸载注册表中 `Fender Studio Pro 8` 的 `InstallLocation` 与用户给的路径一致。 |
| EXE 版本 | `Studio Pro.exe` 的 `FileVersion`、`ProductVersion` 和卸载注册表的 `DisplayVersion` 均为 `8.2.0.114903`，Build `114903`。 |
| 架构 | `Studio Pro.exe`、`PlugInScanner.exe`、安装目录内扫描到的 76 个 DLL 均为 PE Machine `0x8664`（x64）。`Uninstall.exe` 为 `0x014c`（x86）。用户目录中 Stem Separation 同时含 `win_x64` 与 `win_arm64` 分发文件。 |
| 程序目录 | `Scripts\` 有六个内置 `.package`。`Extensions\` 有 `audiobatchconverter`、`mustangmodels`、`presonusstore`、`soundcloud`、`soundsetbuilder`、`studiopromacros`、`studioprotemplates` 和 `tunecore`。另有 `Plugins\`、`Presets\`、`Snapshots\` 和 `devices\`。未发现独立的顶层 `Packages\`。 |
| 用户配置目录 | `C:\Users\demon\AppData\Roaming\Fender\Studio Pro 8`。可见 `Studio Pro.settings`、`customization.settings`、`user.colorscheme`、`user.colorpalette`、`ContentPackages.settings`、`WindowState.settings` 和 `x64\Services.settings`。 |
| 用户扩展 | `C:\Users\demon\AppData\Roaming\Fender\Studio Pro 8\Extensions` 有 `Extensions.settings` 和 `presonus.studioone.stemseparation.win`，后者带 `installdata.xml`、`metainfo.xml` 与 `signature.xml`。当前扫描未见所研究的 MCP 或 Auto-Master-Mute 扩展。 |
| 公共数据和旧目录 | `C:\ProgramData\Fender\Studio Pro 8\installhistory.xml` 存在。`C:\ProgramData\PreSonus\Extensions\presonus.deepflightone` 是旧品牌目录的可见条目，加载状态待核验。 |
| 日志与内容位置 | `C:\Users\demon\AppData\Roaming\Fender\Studio Pro 8\Studio Pro.log` 和 `x64\Actions.log` 存在。Windows 文档目录为 `C:\Users\demon\Documents`。当前配置下 `local://$USERCONTENT/` 的实际解析结果还需通过宿主的 **Options → Locations → User Data** 确认。 |

## 文件与资源身份

表中磁盘相对路径以 `C:\Program Files\Fender\Studio Pro 8` 为基准。`DEFAULT.SKIN` 等嵌入资源在 `Studio Pro.exe` 的 PE `RT_RCDATA`（类型 `10`、语言 `1033`）中。文件偏移可用于复查本次调查使用的同一 build。

| 磁盘路径或嵌入资源 | SHA-256 |
| --- | --- |
| `Studio Pro.exe` | `2dd8ee290e7016d9c1ceaa64f74be7ebacdaf015c0a9b0222ef7b02f198783c0` |
| `cclgui.dll` | `a4ae2fcd30290112c0261d895ede655f4735375221efe475b5118e7fdea41fc4` |
| `cclsystem.dll` | `ec3c0b8af2afa58542c656ca2b0412741c079866068c0d6f8c204d39364bf4c0` |
| `Plugins\jsengine.dll` | `746d2c344881b1ac180f43715be774f90c3ce58687817428cd4ad93096652424` |
| `Extensions\audiobatchconverter\plugins\win_x64\audiobatchconverter.dll` | `ee8801e200351f52713eda41b9d1616a30f6cd1f391dd891780a1c6e0a533842` |
| `Extensions\studiopromacros\scripts\macros.package` | `77fd5a64b3ec1a799d9b311037b577c73ca7dd60855c41b2b2941b8f7ab7c75b` |
| `Scripts\musicedit.package` | `651224c9fe5c03fae387cf37855623420b816053a45d2a3b709c34e55da7440e` |
| `DEFAULT.SKIN`（文件偏移 `0x4F51AC8`，5,353,708 字节） | `c66bbdd8090e987d911d527a6e9114210401ed8d49ffa12d223a78cedd84002f` |
| `DEFAULT.SKIN::engine/editor.xml`（解压后） | `310a94e0e40a715abf6ca4c4e511037fc522d36a9d8432a0200eec1e59aea8e6` |
| `DEFAULT.SKIN::app/windowclasses.xml`（解压后） | `76bbb8c704c4ae7b48595ccfea71a8efb55111b765939c7cd03bdff650381f8d` |
| `Scripts\musicedit.package::ApplyScale.js`（解压后） | `b9db8075ae08d69564d81dca345b45ec284c43870886254c248e0e479414d51c` |
| `Scripts\musicedit.package::Util.js`（解压后） | `f5f5ae0992ccc4d8b6a88b70789188390c2c663092e9d4d391d4b6aea0d6325f` |

- `.package` 有两种实测格式。`macros.package` 是 ZIP，含 247 个成员。`Scripts\musicedit.package` 和 `DEFAULT.SKIN` 是 `PACKAGEF` v1，目录未加密，分别有 28 和 755 个文件。用末尾 64 字节块中的位置读取文件树，按条目记录的文件偏移、存储大小和原大小核对，再按压缩标记用 zlib 解出文本。资源读取与摘要计算均在内存中完成。[CCL 文件格式](https://github.com/cclsoftware/ccl-framework/blob/8a8cab590b1a2e10cdef3df76ea4b2739c92121f/ccl/system/packaging/packagefileformat.h#L28-L87) · [文件树序列化](https://github.com/cclsoftware/ccl-framework/blob/8a8cab590b1a2e10cdef3df76ea4b2739c92121f/ccl/system/packaging/filetree.cpp#L810-L845)
- 本机静态检查使用 Windows 文件版本和卸载注册表、Python 标准库 PE/ZIP/zlib 读取与 `rg` 搜索。研究环境里未发现 REA CLI 或 MCP 工具，也未安装工具或附加宿主进程。路径中的 `::` 表示容器成员，行号从解压后的成员文本第 1 行起算。

## Note Editor、音阶与渲染

| 本机定位 | 可确认的内容 |
| --- | --- |
| `DEFAULT.SKIN::skin.xml:111–114` | `engine/editor.xml` 作为 `Engine` 作用域载入。`skin.xml:3–13` 还声明多条内置 `<Overlays>`，目标含 `skin://cclgui/UserOptionDialog`。这是跨 Skin 替换原生 Form 的本机实例。 |
| `DEFAULT.SKIN::engine/editor.xml:1217–1222,1321–1331` | `MusicEditor.VerticalScale` 将 Piano 和 Drum 分给 `VerticalScale`、`DrumScale`，共享 pitch 数据绑定。中央网格区域声明 `TimeLineView`，样式为 `MusicTimeLine`。绑定标识给出了查找入口，具体视图实现仍待定位。 |
| `DEFAULT.SKIN::engine/editor.xml:142–157,189–209` 与 `app/shared.xml:1975–1978` | `MusicTimeLine` 有背景、黑键行和网格样式资源。`PitchScale` 有 `whitekey`、`blackkey`、`rootkey`、`scalekey` 图块以及 `scalemark` 颜色。当前证据表明样式选择和图块访问有明确位置。逐 MIDI Pitch 的选键逻辑、每次切换参考音阶时的重绘与水平轮廓仍待验证。 |
| `DEFAULT.SKIN::app/windowclasses.xml:292–298` | `ScalePanel` 的 controller 为 `object://studioapp/DocumentManager/ActiveDocument/Editor/MusicEditor`，Form 为 `Engine/MusicScalePanel`。这条 URL 已在本机资源中确认，第三方 `Host.Objects` 能否返回同一控制器待运行探针。 |
| `DEFAULT.SKIN::engine/editor.xml:2858–2885` | `MusicalScale` 分组内绑定 `rootNote`、`scale`、`snap` 和 `Claviature`。可见性单独绑定 `MusicPitchScaleManager/pitchVisibility`，取值 `0`、`1`、`2` 分别对应 `All`、`In Scale`、`Used`。未找到与 `snap` 独立的背景高亮开关。 |
| `DEFAULT.SKIN::engine/editor.xml:1175` | `Note Color` 绑定 `Editing.NoteColoring.noteColoringScheme`。手册说 Scale 模式给音符着色。背景行相关的样式另见 `MusicTimeLine`。[Fender Note Editor 手册](https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Note%20Editor.htm) |
| `Scripts\musicedit.package::classfactory.xml:263–271`、`ApplyScale.js:19–31` | `Apply Scale` 注册为 `EditTask` / `MusicEdit`。其执行阶段读取 `context.musicalScale`，缺省时读取 `context.editor.model.musicalScale`。 |
| `Scripts\musicedit.package::Util.js:10–45,61–78` | 内置任务以 `musicalScale.contains(pitch % 12)` 查询调内成员，另外通过 `functions.modifyPitch` 改写现有音符。探针只复用成员查询。`FillWithNotes.js:96–102` 也使用这两条读取路径。 |
| `Presets\User Presets\Musical Scales\Major.musicalscale` 和 `Presets\User Presets\Color Schemes\Default.colorscheme` | 大调预设含十二项 `semitones` 数据，默认颜色方案提供 `Main` / `Arrangement` 的全局色相、饱和度、亮度和对比度。皮肤资源中的逐样式颜色有独立定义。 |

## Windows 原生模块入口

- `Extensions\audiobatchconverter\plugins\win_x64\audiobatchconverter.dll` 导出 `CCLModuleMain`、`CCLGetClassFactory`。同目录扩展的 `installdata.xml:4–5` 声明 `studioapp.*` 与 `ccl-abi` 28 的要求。`Plugins\jsengine.dll` 也导出同名函数。以上证明本机随附模块的加载约定和导出名，用户目录下可接受的自有扩展包及接口 ABI 还需验证。
- `Studio Pro.exe` 的 PE 导出表为空。其可打印字符串中有 `MusicEditorManager`、`MusicEditorModel`、`pitchVisibility`、`whiteKeyColor` 和 `blackKeyColor`。例如 `pitchVisibility` 在文件偏移 `0x1813CC8`。这些偏移只用于定位静态交叉引用。对象布局、函数地址、签名和 Windows x64 调用约定需重新验证。

## Phase 5 · 绘制路径静态定位

在上述 `Studio Pro.exe` 的同一 SHA-256 上，用 `pefile` 读取 `.rdata`、`.pdata`，用 Capstone x64 反汇编 `.text`。跟踪 RIP 相对字符串引用、条件分支、直接调用与只读区中的函数指针。以下地址均为 `Studio Pro.exe` 的 RVA。观察仅针对磁盘文件。

| RVA | 可复核的静态证据 |
| --- | --- |
| `0x80C9D0`、`0x925E30`、`0x9261D0` | `0x80CB0E`、`0x80CBCF` 分别比较 `TimeLineView`、`VerticalScale`。`0x925E30` 内同时交叉引用 `Engine/MusicEditor`、`VerticalScale` 和 `DrumScale`，`0x9261D0` 内有相邻的 `TimeLineView` 与 `VelocityView` 创建分支。这些位置用于区分同名的宿主视图创建入口。 |
| `0x111CD90` | 同一例程内依次按 `whitekey`、`blackkey`、`rootkey`、`scalekey` 取资源并保存不同指针。四次字符串引用在 `0x111D347`、`0x111D3A2`、`0x111D3FD`、`0x111D458`。`0x111E337` 与 `0x1120892` 都调用该例程，表明资源读取路径有多个调用方。 |
| `0x10E0F30` | `0x10E1026` 和 `0x10E1101` 分别引用 `blackkey.active`、`blackkey.inactive`。这些名称与 `MusicTimeLine` 样式相符。`.rdata` 中有多处对该例程的指针引用，须确认 Note Editor 实际走到的视图和调用点。 |

这些线索将视图创建和样式装载分别定位到本机代码。后续实机已确认，窗口线程运行 `0x111EB10` 的原生琴键绘制和 `0x10D2650` 的背景行绘制。两处可在 Snap 关闭时各自按单个 MIDI Pitch 改写渲染分支。完整函数签名、对象生命周期和可发布模块的加载仍待验证。[Hook 实机调用与截图](hook-validation.md)
