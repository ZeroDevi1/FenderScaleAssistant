# 开发规范与踩坑记录（维护手册）

本文档沉淀 `FenderScaleAssistant` 从 `v0.1.0` 演进至 `v0.4.0` 过程中真实遇到的问题、根因分析、已落地的解决方案与后续维护准则，便于新会话快速接手，避免重复踩坑。

---

## 一、CCL Skin 与原生 UI 踩坑

### 1. 严禁 `<Import url="@fenderbase"/>`（曾导致检查器全局黑字与边框丢失）

- **现象**：在 `extension/scripts/skin/skin.xml` 中加入 `<Import url="@fenderbase"/>` 后，Note Editor 左侧检查器中的 `长度 / 1/16 / 规整节拍 / 音阶 / D / Major / 参考来源` 全部变为纯黑且 `SelectBox` 丢失边框，和弦选择器中的 `ChordRecommendationLabel` 也变黑。
- **根因**：反解 `Studio Pro.exe` PE 资源中的 `FENDERBASE.SKIN` 后确认，其内含原始未着色 `ColorScheme`、`LabelColor` 与 `SelectBox` 定义，导入后会遮蔽宿主深色主题的 `<External name="@Main.*"/>` 解析链。
- **规范**：
  - `skin.xml` 仅保留 `<Externals>`（`@Main.*`、`Standard.*`、`PresonusUI`、`StandardUI`）与按需 `<Import url="@musicshared"/>`（仅含和弦选择器专用颜色与按钮样式，不污染全局控件）。
  - 自定义文字样式必须显式声明 `<Color name="textcolor" color="@Main.LabelColorPrimary"/>` 或 `@Main.LabelColorSecondary`，不依赖隐式默认色。

### 2. 严禁另起 Win32 / GDI+ 外部浮窗

- **现象**：早期将和弦助手实现为独立 Win32/GDI+ 窗口，视觉风格与 Studio Pro 严重割裂，且需要额外 IPC / 命令表同步，交互卡顿。
- **规范**：
  - 凡宿主已有对应交互入口（如和弦选择器），一律通过原生 CCL `<Overlay>` 在原位置无缝拓展。
  - 当前通过 Overlay 覆写 `Engine/ChordInspectorContent`（扩展窗口尺寸为 `600×400`）与 `Engine/ChordSelector`，100% 保留宿主原生顶栏、底栏 `✦` 按钮与蓝色高亮 `KeyboardView`，在空白 `40px` 底栏中以原生 `ChordSelectorUnderlineButtonStyle` 嵌入 **编辑 / 列表 / 邻近 / 五度圈 + 自动→**。

### 3. 宿主 9-slice 按钮横向过度拉伸导致悬停偏移

- **现象**：将 `MUSICSHARED.SKIN` 的 `ChordSelectorButtonStyle` 直接用于宽 `140px` / `556px` 的和弦推荐按钮时，悬停高亮框左侧明显右偏。
- **根因**：原生 `ChordSelectorButtonBackgroundShape` 在 `64×64` 画布上使用 `size="6,6,52,52"`（约 10% 内边距），拉宽至 `556px` 时左侧留白会被等比拉伸至 ~52px。
- **规范**：宽列表行与紧凑圆盘/弧形按钮需在 `skin.xml` 中定义专用 `<Shape>`（如 `FsaRowButtonBgShape` `556×24` 与 `FsaCompactButtonBgShape` `64×64` 仅 1px 内边距），背景色仍绑定 `@Main.ChordSelectorButtonHighlightColor` / `@Main.ActiveColor`。

### 4. Overlay 内部引用子 Form 时勿误用 `skin://hostapp/...` 绕过自身 Overlay

- **现象**：同时 Overlay 覆写 `Engine/ChordInspectorContent`（`600×400`）和 `Engine/ChordSelector`（`FsaChordSelector`）时，如果在 `FsaChordInspectorContent` 内写 `<View name="skin://hostapp/Engine/ChordSelector"/>`，CCL 会直接加载宿主原始 `320px` 的 `ChordSelector`，导致窗口虽拉高到 `400px` 却完全看不到拓展标签且底部空出 `80px`。
- **规范**：需要引用自己扩展中的目标 Form 时，直接写局部名 `<View name="FsaChordSelector"/>`；仅在明确需要复用宿主原始未改写控件（如 `skin://hostapp/Engine/ChordSelectorBottomPanel`）时才加 `skin://hostapp/` 前缀。

### 5. `<ScrollView>` 内 `<Target>` 的 Controller 作用域隔离

- **现象与要点**：原生可滚动列表使用 `<ScrollView options="autohidev small transparent noscreenscroll mousescroll"><Target name="FormName" width="..."/></ScrollView>`；由于 `<Target>` 实例化独立 `<Form>`，不会继承外层的 `<using controller="..."/>`，**必须在目标 `<Form>` 内部重新声明 `<using controller="object://FenderScaleAssistant"/>`**。

### 6. 原生矢量 `<Shape>` 绘制圆形与同心弧

- **要点**：CCL `<Shape>` 支持 `<Ellipse>`、`<Line>`、`<Rectangle>`、`<Triangle>`。不写 `style="scale"` 且显式指定 `size="0,0,W,H"` 时按 1:1 像素渲染，可精准绘制 360° 双环五度圈（`FsaCofWheelShape`）与三层同心椭圆弧邻近雷达（`FsaProxRadarShape`），且与 `@Main.OuterRingBackcolor` / `@Main.InnerRingBackcolor` / `@Main.ChordSelectorSectorDividerColor` / `@Main.ActiveColor` 主题联动。

### 7. 宿主原生 `.SKIN` 资源静态核查方法（杜绝盲猜 XML）

- `Studio Pro.exe` PE 资源中的 `DEFAULT.SKIN`、`MUSICSHARED.SKIN`、`FENDERBASE.SKIN` 等均为 **8 字节 `PACKAGEF` 魔数 + 多段 zlib（`78 DA`）流**。修改或新增 Overlay 前，优先用 Python `pefile + zlib.decompressobj()` 核对宿主原始 Form、Style、属性名与尺寸约束，严禁凭猜测写 CCL 标签。

---

## 二、钢琴卷帘绘制与视觉交互踩坑

### 1. 「主音标记」必须独立于「跟随调式」

- **问题**：早期仅在 `followScale` 开启时同步 `KeyboardRenderer + 0xF7`，导致关闭「跟随调式」后勾选「主音标记」无效。
- **规范**：`ScopedRootMarkFlag` 独立读取 `rs.rootMark`，与 `ScopedShadowScale`（读取 `rs.followScale`）完全解耦。

### 2. 白键 `C` 音级与 `C#` 黑键、`C 3`/`C 4` 标号重叠

- **问题**：钢琴卷帘白键 `C` 的右侧被宿主 `C 1..C 8` 占据、上半部分被 `C#` 黑键覆盖，统一右对齐会导致音级符号被黑键压住或与 `C 4` 重叠。
- **规范**：在 `DrawPianoKeyDegrees`（`native/src/scale_hooks.cpp`）中对 `pc == 0` 的白键单独定位到 `C#` 黑键下方、`C X` 左侧的左下空白带（`rightAlign = 0`），非 `C` 白键与黑键则适当放大字号并左移避让右边缘。

### 3. 浅色钢琴卷帘的网格线与播放线对比度

- **要点**：仅将钢琴卷帘背景改为浅色会导致浅灰小节线与白色播放线难以辨认；必须同步调整 `MusicTimeLine` 的 5 套 52 字节调色板（active/inactive/background/activeLoop/inactiveLoop）中的拍线/小节线/细分线颜色，并拦截 `TimeLineView::updateCursorColor` 调用 `CursorSprite::setColor` 将播放线切换为深炭黑。

---

## 三、插件自动图钉（Auto-Pin）踩坑

### 1. `createEditorView` 期间窗口尚未就绪

- **问题**：在 `PlugInEditorController::createEditorView` 回调内直接查活动窗口置位图钉往往拿到空窗口或旧窗口，导致 Auto-Pin 看起来“没有作用”。
- **解决**：创建隐藏消息派发窗口（`HostDispatchWndProc`），在 `createEditorView` 返回后通过 `PostMessage` + 短周期定时器重试，待 UI 线程完成窗口挂载后再经 `WindowManager -> getActiveWindow -> findDetachedFrame -> setPinned` 置位。

### 2. 防止工程恢复与选轨跟随误钉所有窗口

- **规范**：必须配套 Hook `DeviceEditorManager::restoreState` 与 `DeviceEditorManager::onTrackFollowSwitch`，用 `thread_local` 守卫标志跳过工程加载恢复和选轨自动切窗期间的 Auto-Pin 触发，仅对用户主动新开的插件窗口生效。

---

## 四、字节码驱动 Hook 与性能优化规范

### 1. 放宽版本号 + 两级字节码唯一匹配（`host_offsets.h` / `scale_hooks.cpp`）

- 启动时通过 `LogHostModuleInfo` 仅记录宿主进程名与 `FileVersion`，不再硬性拦截非 `8.2.0.114903` 版本。
- `ResolveByPattern` 采用两级策略：
  1. **快速路径**：先在 PE `.text` 段合法边界内校验基线 `hintRva`（O(1) 命中）。
  2. **跨版本 AOB 回退**：未命中时扫描整个 `.text` 段，**必须严格全局唯一命中（`hitCount == 1`）**；`0` 次或 `>= 2` 次歧义均直接跳过不注入。
- 编写新的 `BytePattern` 时，仅对 RIP 相对位移（`call rel32`、`lea/mov [rip+disp32]`）和短跳转位移填 `??`，**务必保留关键结构体字段偏移字节**，从而在未来大版本结构体布局变化时自动拒配保护宿主。
- 任何新签名上线前，必须用 Python 扫描 `Studio Pro.exe` / `cclgui.dll` 完整 `.text` 段确认 `count == 1`。

### 2. 零硬编码数据 / 虚表 RVA 与按功能组降级

- 禁止新增硬编码数据段/虚表 RVA：
  - `MusicTimeLine` 虚表：扫描 `.rdata` 相邻指针 `{ drawMusicBg, drawVertGrid }` 反推 `-0x158`。
  - `MusicEventTheme` / `PopupFrameItem`：通过 `CCL::Object::getClassInfo()`（虚表 `+0x20`）比对类名，热路径配正/负原子 vtable 缓存。
  - `cclgui.dll` `WindowManager`：扫描 `.text` 中 `lea rcx, [rip+disp32]; call getActiveWindow`，要求 `>= 2` 处调用点一致指向同一单例地址。
- 全部 Hook 按 7 个功能组独立安装与降级；任意组失配仅跳过该组，0 组匹配时不锁定 DLL 常驻。

### 3. 热路径性能准则

- `DetourDrawGrid`、`DetourDrawKeyboard`、`DetourComputeNoteColors` 每秒触发数百至数千次：
  - 状态读取统一走 `StateSync::GetRenderState()` 单次 64-bit 原子加载。
  - 琴键音级 `CclString` 惰性缓存在 `g_romanDegreeCache[12]` / `g_arabicDegreeCache[12]`，卸载时统一释放。
  - `DetourEditorChordsUpdate` 使用栈缓冲 + FNV-1a 文本哈希，和弦文本未变时直接返回。
  - 避免在热路径构造 `std::string` / `std::vector` 或调用高频日志。

---

## 五、乐理引擎与状态文件注意事项

- **UTF-8 BOM 容错**：Windows 工具或编辑器保存 `FenderScaleAssistant.state` 时可能写入 UTF-8 BOM，`state_sync.cpp` 解析键值行时必须跳过前导 BOM 与空白。
- **乐理等音拼写**：顺阶和弦随调号选择升降号（`preferFlatsForKey`），但借用降级和弦（`bII / bIII / bVI / bVII`）应始终优先降号拼写（如 C 大调下为 `Db / Eb / Ab / Bb`，避免 `C# / D# / G# / A#`）。
- **中英本地化覆盖**：`extension/metainfo.xml`、`extension/scripts/classfactory.xml`（全部 `EditTask`）与 `skin.xml` 必须同步维护中英文，避免右键菜单或“最近使用的项”出现英文残留。

---

## 六、提交前标准检查清单

1. **XML 校验**：用 Python `xml.etree.ElementTree` 解析 `extension/**/*.xml`，确认无语法错误且 `skin.xml` 不含 `@fenderbase`。
2. **JS 校验**：运行 `node --check extension/scripts/ScaleAssistant.js`，必要时在 Node `vm` 中抽检和声算法输出与拼写。
3. **原生编译打包**：运行 `python .\build.py`（发版时加 `--release-zip <ver>`），确认 MSVC x64 零警告零错误。
4. **交付边界**：不直接操作运行中的 Studio Pro 8 或 `%APPDATA%\Fender\Studio Pro 8\Extensions`；提交前检查 `git status`，确保排除 `dist/` 构建产物与临时文件。

---

## 七、UI 宁缺毋滥、菜单图标与多轨控制器踩坑（v1.1 沉淀）

### 1. 左侧检查器（`182px`）拥挤与“AI 拼接感”反模式

- **现象**：早期将和声编配与多轨增强的大量按钮、下拉框与只读状态提示文本直接堆进 `music_editor_inspector.bottom`，不仅挤出滚动条遮挡原生 `长度 / 音阶`，无边框 `ButtonBoxNorm` 文本网格与被截断的状态文字也显得极不原生。
- **规范**：
  - **UI 宁缺毋滥**：左侧检查器只放静默属性开关/下拉，严禁堆砌动作按钮墙或“选中音符后点击…”类状态提示条。
  - **按交互频次归位**：瞬时编辑命令归入 **操作（Musical Functions）菜单 + 键盘快捷键**；默认风格与外观配置收纳到 **选项 → 高级 → 编辑（`editing_options`）**；高频切换开关只以宿主同规格纯图标钮就近嵌入对应原生顶栏（如 `Engine/MusicTrackListInspectorPanel` 顶栏 `x=64 / x=96` 的 `32×30` `Shared/TopButtonSingle`）。

### 2. 音乐函数菜单分组与 `ClassIcon` 图标加载机制

- **菜单分组（已反汇编 `0x105E333..0x105E4CE` 核实）**：
  - 宿主 `MusicEdit` 内置 8 个原生分组：`MusicGlobal`（全局）、`MusicPitch`（音高）、`MusicVelocity`（力度）、`MusicQuantize`（量化）、`MusicTime`（时间）、`MusicMute`（静音）、`MusicProcess`（处理）、`MusicChords`（和弦）。
  - 使用未注册分组（如 `Scripts`）会被平铺堆在右栏底部；和弦类命令应使用 `MusicChords` 并配置 `menuPriority`。
- **图标为何不显示及根治方案（已反汇编 `0x1307CC0` 核实）**：
  - 宿主通过 `GetClassIcon (0x1307CC0)` 构造 `ClassIcon:<category>:<subCategory>:<name>`（**会将命令名中的 `/` 替换为 `-`**），但只查询 `hostapp` 主主题与默认主题；且 CCL `<Overlay>` 仅拦截 `Form`，不拦截 `Theme::getImage`。
  - **解决**：框架层通过 `framework/native/src/cmd_icon_bridge.cpp` Hook `GetClassIcon`，仅在宿主返回 `nullptr` 时回退调用 `ThemeManager::getTheme("studioonemodframework.core.retained")->getImage(...)` 读取 `SkinComposer` 生成的 `<ShapeImage>`。
- **CCL `<Shape>` 语法坑**：`<Line>` 属性为 `start="..." end="..."`（非 `from`/`to`），`<Triangle>` 为 `point1/point2/point3`（非 `p1/p2/p3`），所有坐标与 `Pen.width` 一律用整数。

### 3. `MultiTrackFocusSelector` 与背景音符渲染实测结论

- **切忌凭邻近字符串猜 JS 属性（已反汇编 `0xA7D800..0xA7EF20` 核实）**：
  - `MusicEditorModel.multiTrackEditor`（`MultiTrackFocusSelector`）在 JS 侧暴露的 8 个真实方法为：`showTrack(track, bool)`、`editTrack(track, bool)`、`showTracks`、`editTracks`、`isVisibleTrack(track)`、`isEditTrack(track)`、`setFocusTrack(track)`、`getFocusTrack()`。
  - 邻近字符串 `editList` / `backgroundList` / `multiEdit` 仅用于工程 XML 状态序列化（`0xA7D854` / `0xA7DA78`），**并非 JS 属性**；复数 `editTracks` 不接受普通 JS 数组。
  - **正确用法**：通过 `TrackList.numTracks` + `TrackList.getTrack(i)` 枚举轨道，结合 `isVisibleTrack` / `isEditTrack` 判定当前态，用单数 `editTrack(track, bool)` 与 `showTrack(track, true)` 精准切换“仅编辑当前轨（其余仅作背景防误点）”与“允许编辑多轨”。
- **背景音符渲染标志位（已反汇编 `0x10F1010` 核实）**：
  - `MusicEventTheme::computeNoteColors` 第 5 参数 `flags & 0x0C`（`+0x9F7` 探针 `41 F6 C7 0C`）标识多轨非当前活动轨的背景音符（宿主原生按 `0.6f` 填充 / `0.4f` 边框淡化），可经 `HookPolicy::Chainable` 无冲突调节透明度、降饱和/鬼影淡灰与隐藏背景力度条。
