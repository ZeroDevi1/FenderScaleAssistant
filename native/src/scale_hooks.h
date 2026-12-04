#pragma once

namespace fsa {

// 管理 Studio Pro Note Editor 背景行与琴键绘制的原生 Hook 生命周期
class ScaleHooks {
public:
    static bool Install();
    static void Uninstall();
    static bool IsInstalled() noexcept;
};

} // namespace fsa
