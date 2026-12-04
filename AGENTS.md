# FenderScaleAssistant 项目开发准则

本文档面向所有后续维护与开发会话，汇总不可违反的红线与核心工程规范；完整踩坑案例与排查方法见 [research/dev-guide.md](research/dev-guide.md)。

## 1. 原生 UI 同步原则（强制）

- **所有通过 Hook 或扩展新增的功能，在 UI 上必须与 Fender Studio Pro / Studio One 保持完全同步，做出原生内置的味道，严禁出现出戏、割裂或一眼假的界面。**
- **优先拓展宿主原生面板**：凡宿主已有对应视图（如顶部音阶面板、左侧检查器、选项设置页、和弦选择器 `Engine/ChordInspectorContent` & `Engine/ChordSelector` 等），一律通过原生 CCL Skin `<Overlay>` 在原位置无缝扩展，不另起割裂的外部窗口。
- **严禁独立的非原生自绘浮窗**：禁止用 Win32 / GDI+ / 自绘弹窗去替代或复制宿主已有的原生交互面板（既视觉割裂又容易卡顿）。
- **严格复用宿主原生样式体系**：控件优先使用 `skin://hostapp/...` 内置样式、圆角容器、悬停反馈、下划线高亮和 `@Main.*` 配色体系，自动适配宿主深浅主题与缩放，不硬编码违和配色。
- **禁止在扩展 `skin.xml` 中 `<Import url="@fenderbase"/>`**：`FENDERBASE.SKIN` 会覆盖宿主深色主题的 `LabelColor` 与 `SelectBox` 样式，导致 Note Editor 检查器黑字与边框丢失；仅保留 `<Externals>` 与按需 `<Import url="@musicshared"/>`，自定义文本显式使用 `@Main.LabelColorPrimary` / `@Main.LabelColorSecondary`。
- **尊重功能归属与界面克制**：不把和弦功能按钮塞进无关的音阶检查器或音阶面板；不重复添加与宿主原有入口重叠的冗余按钮。
- **完整中英 i18n**：`extension/metainfo.xml` 与 `extension/scripts/classfactory.xml` 均需提供 `<?language zh?>` 本地化条目；Skin 界面通过 `langZh` `<Variant>` 切换，词条对齐宿主官方中文。

## 2. Native Hook 安全与性能规范

- **字节码驱动 + 唯一匹配（不硬锁版本号）**：加载时不因 `FileVersion` 拒绝启动，而是以基线 RVA 为快速路径，失配时在 `.text` 全段执行掩码 AOB 扫描；仅当**严格全局唯一命中（`hitCount == 1`）**且关键结构体偏移吻合时激活，否则跳过该功能组不注入。
- **零硬编码数据 / 虚表 RVA**：虚表（`MusicTimeLine`、`MusicEventTheme`）、`PopupFrameItem` 与 `cclgui.dll` `WindowManager` 一律动态解析（`.rdata` 指针扫描 / `CCL::Object::getClassInfo()` / RIP 调用点一致性校验）。
- **按功能组独立降级**：各功能组独立验证与安装，单组失配不影响其余组；0 组匹配时不锁定 DLL 常驻，卸载时恢复全部原始字节。
- **绘制 / 着色热路径零堆分配**：合并状态为单次原子读取（`StateSync::GetRenderState()`），复用的 `CclString` 惰性缓存并在 `Uninstall()` 释放，字符串解析走栈缓冲与哈希快跳，vtable 类型判断使用正/负原子缓存。

## 3. 宿主基线与交付边界

- 基线宿主：Windows x64 **Fender Studio Pro 8.2.0 Build 114903**（`C:\Program Files\Fender\Studio Pro 8\Studio Pro.exe`）。
- 构建与验证分工：助手负责代码修改、XML 校验、`node --check`、算法抽检与 `python .\build.py` 编译打包；Studio Pro 8 的关闭、安装（`.\scripts\install.ps1`）与实际 GUI 验收由用户本人完成，助手不直接操控宿主进程或覆盖 `%APPDATA%\Fender\Studio Pro 8\Extensions`。
- 仓库洁净：`dist/` 构建产物、`.env` 与临时脚本不纳入 Git 提交。
