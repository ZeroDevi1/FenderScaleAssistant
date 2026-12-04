#pragma once

namespace fsa {

// 管理 Studio Pro Note Editor、走带与插件自动图钉的原生 Hook 生命周期
class ScaleHooks {
public:
    static bool Install();
    static void Uninstall();
    static bool IsInstalled() noexcept;
};

} // namespace fsa
