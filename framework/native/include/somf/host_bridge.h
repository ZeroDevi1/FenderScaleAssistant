#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <windows.h>

namespace somf {

// 宿主二进制元数据
struct HostBinaryInfo {
    std::string exeName;
    std::string fileVersion;
    bool isBaseline = false;
};

// 热路径零开销虚表正/负缓存（1 正槽 + 4 负槽，防止多视图混绘时负槽抖动退化为反射）
class VtableTypeCache {
public:
    static constexpr size_t kNegativeSlots = 4;

    void Reset() noexcept {
        positive_.store(0, std::memory_order_release);
        for (auto& slot : negatives_) {
            slot.store(0, std::memory_order_release);
        }
        nextNegSlot_.store(0, std::memory_order_relaxed);
    }

    bool Matches(const void* obj, const char* expectedClassName) noexcept;

private:
    std::atomic<uintptr_t> positive_{0};
    std::atomic<uintptr_t> negatives_[kNegativeSlots] = {};
    std::atomic<uint32_t> nextNegSlot_{0};
};

// 宿主 CCL 反射、通用 UI 线程派发器与重绘桥接
class HostBridge {
public:
    static constexpr size_t kObjectGetClassInfoVtableOffset = 0x20;
    static constexpr size_t kClassInfoParentOffset = 0x08;
    static constexpr size_t kClassInfoNameOffset = 0x18;

    static HostBinaryInfo QueryHostBinaryInfo(HMODULE hostModule, const wchar_t* baselineVersion);
    static void RequestHostRepaint() noexcept;

    // 读取 CCL::Object 的类名及判断继承链（纯只读 + 边界防护）
    static const char* GetCclClassName(const void* obj) noexcept;
    static bool InheritsCclClass(const void* obj, const char* targetClassName) noexcept;

    // 通用 UI 线程派发器：需在宿主主 UI 线程按需惰性初始化，销毁时自动切回创建线程
    using UiTaskFn = void (*)(void* userData);
    static bool EnsureUiDispatcherOnCurrentThread() noexcept;
    static bool PostUiTask(UiTaskFn fn, void* userData, uint32_t delayMs = 0) noexcept;
    static void ShutdownUiDispatcher(bool isProcessTerminating) noexcept;
};

} // namespace somf
