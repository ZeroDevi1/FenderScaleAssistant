# Relative Scale Assistant 可行性报告

**结论适用于 Windows x64 Studio Pro 8.2.0 Build 114903。** 已验证的 JavaScript + Skin XML 路线无法满足完整 MVP。原生琴键和背景行的 Hook 已实机通过单音高验证，两处可在 Snap 关闭时同时生效。可长期加载的原生实现和完整音阶功能仍待验证。[Script/Skin 实测](runtime-analysis.md) · [Hook 实测](hook-validation.md)

## 逐项判定

| 问题 | 判定 |
| --- | --- |
| 能否访问原生钢琴卷帘 | 脚本已取得活动 MusicEditor、编辑上下文、模型和 Part。用户 Skin 已替换原生 Scale Panel 和琴键 Form。探针在该控制器上查找 **VerticalScale** 和 **TimeLineView** 均未返回实例。 |
| 能否读取与设置参考音阶 | **可读。** 已读取主音、调内音高集合、Snap 和可见性。原生 UI 可将编辑器设为 D Major，同时工程保持 C。工程从 C 切到 G 后编辑器跟到 G。脚本写入、工程持久化和独立锁定尚未实测。独立锁定应由扩展持有参考音阶并供渲染使用。 |
| 能否解耦背景提示与吸附 | **已验证的原生控制路径无法解耦。** Snap 开启后出现原生背景和键边提示。Note Color 可单独按音阶给事件着色。In Scale 会隐藏调外行。 |
| 能否改变黑白键颜色与布局 | **可换全局键图和调整 Form 布局。** Snap Off 下，C Major 与 D Major 的琴键像素完全一致。F♯、C♯ 仍是原生黑键，F、C 仍是原生白键，D 无独立高亮。相对几何、音级文字仍待实现。 |
| 能否自由输入 | **宿主基线已通过绘制、拖拽和撤销。** D Major、All、Snap Off 下，F3 可直接绘入，也可拖到 C3。剪贴板、录音、播放、保存和其他 MVP 行为仍需对原生扩展原型做回归验证。 |
| Hook 是否可行 | **至少对本机 build 的原生琴键和背景行可行。** 有时限的硬件断点通过保留宿主绘图调用并替换单音高的分支结果得到实机变化，分离后画面恢复。普通 CCL 扩展能否直接接管绘制及长期模块加载仍待验证。 |

## Windows 原生路线和最小实验

1. **先验证正常扩展加载。** 针对 Build 114903 与已核对的 EXE、CCL DLL 哈希，用 Windows x64 MSVC 构建最小 CCL 服务。对照本机随附模块的 ABI 28 manifest 和 **CCLModuleMain / CCLGetClassFactory**，通过普通 Extensions 流程安装。服务只记录初始化、线程标识和退出。使用不兼容 build 时保持禁用。用户目录加载、签名要求和借用内置控制器的可行性以宿主结果为准。[宿主证据](host-analysis.md#phase-5--绘制路径静态定位) · [CCL 服务模板](https://github.com/cclsoftware/ccl-framework/blob/8a8cab590b1a2e10cdef3df76ea4b2739c92121f/tools/ccl/builder/templates/servicetemplate/source/plugmain.cpp#L20-L72)
2. **确认能在原生 Form 中注册可绘制的 View。** 先在独立窗体验证 **IViewFactory** 与回收，再用测试工程验证宿主 **MusicEditor** 创建相关 View 时，原生扩展能否安全取得现成控制器和绘图上下文。逐音高绘制的实机断点可用于校验两处调用。[CCL View 工厂](https://github.com/cclsoftware/ccl-framework/blob/8a8cab590b1a2e10cdef3df76ea4b2739c92121f/ccl/gui/skin/skinmodel.cpp#L3035-L3072) · [原生绘制实测](hook-validation.md)
3. **验证可长期加载的渲染实现。** 若需要 Hook，先核对已命中的两处绘制入口的签名和对象生命周期。参考音阶由扩展状态提供，绘制按真实 MIDI Pitch 分类。先验收 D Major 的 F♯、C♯、F、C 与主音 D，再核验工程转 G 时仍锁定 D Major、切换参考音阶前后 MIDI Pitch 一致、缩放滚动以及 F3 绘制、拖到 C3 和 Undo。之后验证录音、播放、保存和编辑器重建。宿主签名或绘制上下文不匹配时停用试验模块。
4. **按独立工程回滚。** 原生实验存在宿主崩溃和编辑器生命周期不匹配风险。实验只开测试工程。正常退出后移走本扩展并重启，核对自定义服务和标记消失、原生琴键恢复。挂接调试器、加载自有原生模块或试行 Hook 前，按用户授权边界确认相应阶段。

当前交付包含 Script/Skin 结论、只读探针和两处宿主绘制入口的单音高 Hook 对照。Native MVP 仍需验证正常加载、持续重绘和完整交互回归。
