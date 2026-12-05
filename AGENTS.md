# Studio One Mod Framework 项目开发准则

本文档面向所有后续维护与开发会话，汇总不可违反的红线与核心工程规范；历史踩坑案例见 [research/dev-guide.md](research/dev-guide.md)，新增 Mod 教程见 [docs/MOD_DEVELOPMENT.md](docs/MOD_DEVELOPMENT.md)。

## 1. 模块化 Mod 优先原则（强制）

- **新增功能一律作为独立 Mod 落在 `mods/<mod-id>/`**：通过 `mod.json`、`SOMF_REGISTER_MOD`（C++）、`SomfRuntime.registerMod`（JS）与声明式 Skin 插槽接入，**严禁在 `dllmain.cpp`、`mod_manager.cpp`、`hook_registry.cpp`、`state_store.cpp` 或 `runtime.js` 中硬编码具体业务 Mod 逻辑**。
- **跨 Mod 协作走框架契约**：
  - Native 层同目标函数协作使用 `HookPolicy::Chainable`，禁止覆盖其他 Mod 的 Hook。
  - JS 层跨 Mod 交互通过 `SomfRuntime.emit(...)` / `SomfRuntime.on(...)` 事件总线解耦。
  - Skin 层共享宿主面板（如 `EditingOptionsContent`、`MusicEditorInspectorContent`、`MusicScalePanelContent`、`MusicTrackListInspectorPanel`、`ColorSchemeOption.Score`）一律使用 `skin.slots` 插槽注入，由 `tools/skin_composer.py` 在构建期按优先级合并并做冲突校验。

## 2. 原生 UI 同步原则（强制）

- **所有新增 UI 必须与 Studio One / Fender Studio Pro 保持完全原生质感，严禁出戏、割裂或自绘外部 Win32/GDI+ 浮窗**。
- **UI 宁缺毋滥与功能归位原则（强制）**：
  - **禁止在狭窄的 Note Editor 左侧检查器（`182px`）堆砌按钮墙、下拉动作条或“操作提示/状态栏”文本框**；`ButtonBoxNorm` 仅适合单图标工具开关，不得用于平铺文本按钮网格。
  - **按使用场景严格归位**：瞬时编辑动作（转位、Voicing、声部选择等）归入**键盘快捷键 + 操作菜单**；默认偏好与外观参数统一收纳至 **选项 → 高级 → 编辑（`editing_options`）**；确需常驻编辑界面的高频开关，只允许以宿主同规格纯图标钮（如 `MusicTrackListInspectorPanel` 顶栏 `32×30` `Shared/TopButtonSingle`）就近嵌入原生留白，并随 Mod 启停开关显隐。
- **音乐函数菜单归类与矢量图标（强制）**：
  - 所有 `MusicEdit` 命令必须在 `mod.json` 中显式声明宿主原生 `menuGroup`（`MusicChords` / `MusicPitch` / `MusicGlobal` / `MusicProcess` / `MusicTime` / `MusicQuantize` / `MusicVelocity` / `MusicMute`，禁止落入无标题的 `Scripts`）、`menuPriority` 与 `20×20` 矢量 `icon`（由 `SkinComposer` 自动映射 `ClassIcon:EditTask:MusicEdit:<name>`，并经框架 `cmd_icon_bridge.cpp` 回退加载）。
  - CCL `<Shape>` 图元严格使用**整数坐标**、`Line(start/end)` 与 `Triangle(point1/point2/point3)`，严禁小数坐标或非标属性名。
- **严格复用宿主原生样式体系**：优先使用 `skin://hostapp/...` 与 `@Main.*` 配色体系，自动适配宿主深浅主题与缩放。
- **禁止在任何 Skin 片段或合成结果中出现 `<Import url="@fenderbase"/>`**（`SkinComposer` 已做构建期强制拦截）；自定义文本显式使用 `@Main.LabelColorPrimary` / `@Main.LabelColorSecondary`。
- **完整中英 i18n**：`mod.json` 中的命令、`framework/extension/metainfo.xml` 与各 Mod 的 `.en.xml` / `.zh.xml` 插槽必须同步维护中英文。

## 3. Native Hook 安全与性能规范

- **通用 Hook 引擎与冲突管理**：一律通过 `somf::HookRegistry`（底层 vendored MinHook v1.3.4）注册 Hook，禁止手写裸 `VirtualProtect` + `memcpy` 跳板；每个 Detour 入口必须使用 `somf::ScopedHookCall` 守卫以保证两阶段排空卸载零 UAF。
- **AOB 匹配必须配合 ABI 契约（`AbiOffsetProbe`）**：不仅验证函数入口唯一 AOB，还必须在函数体窗口内验证或动态提取关键结构体字段偏移与虚表槽位；任一契约失配时安全降级并写入 `Diagnostics`。
- **零硬编码数据 / 虚表 RVA**：虚表与全局单例一律走 `SignatureResolver::FindVtableByAdjacentSlots` / `FindRipSingletonByCallSite` 与 `HostBridge::GetCclClassName` + `VtableTypeCache`。
- **热路径零堆分配**：各 Mod 在 `OnStateChanged` 中将配置打包为自己的原子变量，绘制/着色热路径单次原子加载，UI 延迟任务统一走 `HostBridge::EnsureUiDispatcherOnCurrentThread` / `PostUiTask`（保证同线程销毁）。
- **宿主 JS 对象与反射接口必须经脚本包或反汇编核实**：严禁仅凭二进制邻近字符串猜测 JS 属性或数组形参（如序列化键名 `editList`/`backgroundList` 并非 JS 属性，须核实实际方法签名与参数类型后再编码）。

## 4. 宿主基线与交付边界

- 基线宿主：Windows x64 **Fender Studio Pro 8.2.0 Build 114903**（`C:\Program Files\Fender\Studio Pro 8\Studio Pro.exe`）。
- 助手负责代码实现、XML/SkinComposer 校验、`node --check`、ABI 探针二进制校验与 `python .\build.py` 编译打包；Studio Pro 8 的关闭、安装（`.\scripts\install.ps1`）与实际 GUI 验收由用户完成，不直接操控宿主进程或写入 `%APPDATA%\Fender\Studio Pro 8\Extensions`。
- 仓库洁净：`dist/`、`showcase/node_modules/`、`showcase/out/`、`.env` 不纳入 Git 提交。
