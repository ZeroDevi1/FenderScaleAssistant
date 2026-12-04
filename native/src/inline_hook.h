#pragma once

#include <cstddef>
#include <cstdint>

namespace fsa {

// 面向 14–32 字节无 RIP 相对指令函数序言的 x64 绝对跳转内联 Hook
class InlineHook {
public:
    static constexpr size_t kMinPatchSize = 14;
    static constexpr size_t kMaxPatchSize = 32;

    InlineHook() = default;
    ~InlineHook();

    InlineHook(const InlineHook&) = delete;
    InlineHook& operator=(const InlineHook&) = delete;

    bool Install(void* target, void* detour, const uint8_t* expectedPrologue, size_t expectedLen);
    void Uninstall();

    bool IsInstalled() const noexcept { return installed_; }
    void* Trampoline() const noexcept { return trampoline_; }

private:
    void* target_ = nullptr;
    void* trampoline_ = nullptr;
    uint8_t originalBytes_[kMaxPatchSize] = {};
    size_t patchSize_ = 0;
    bool installed_ = false;
};

} // namespace fsa
