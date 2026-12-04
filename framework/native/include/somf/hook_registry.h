#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace somf {

enum class HookPolicy : uint8_t {
    Exclusive = 0, // 同一目标地址只允许一个 Mod 挂载，冲突时拒绝安装
    Chainable = 1, // 允许多个 Mod 链式挂载同一目标地址，自动串联调用链并安全摘链
};

// 单个 Hook 的运行时句柄：提供线程安全的下一跳指针、启停标志与在途调用计数
struct HookHandle {
    uint32_t id = 0;
    void* target = nullptr;
    void* detour = nullptr;
    std::atomic<void*> nextFn{nullptr};
    std::atomic<bool> enabled{false};
    std::atomic<uint32_t> inFlight{0};

    template <typename Fn>
    Fn Next() const noexcept {
        return reinterpret_cast<Fn>(nextFn.load(std::memory_order_acquire));
    }

    bool IsEnabled() const noexcept {
        return enabled.load(std::memory_order_acquire);
    }

    bool IsRegistered() const noexcept {
        return id != 0 && target != nullptr;
    }
};

// RAII 守卫：在每个 Detour 入口构造，自动维护在途调用计数以保证卸载/脱钩期零 UAF
class ScopedHookCall {
public:
    explicit ScopedHookCall(HookHandle& handle) noexcept
        : handle_(handle), active_(false), counted_(false) {
        if (handle_.enabled.load(std::memory_order_acquire)) {
            handle_.inFlight.fetch_add(1, std::memory_order_acq_rel);
            counted_ = true;
            // 双重读取：避免在 enabled 变为 false 的临界窗口进入业务逻辑
            active_ = handle_.enabled.load(std::memory_order_acquire);
        }
    }

    ~ScopedHookCall() noexcept {
        if (counted_) {
            handle_.inFlight.fetch_sub(1, std::memory_order_release);
        }
    }

    ScopedHookCall(const ScopedHookCall&) = delete;
    ScopedHookCall& operator=(const ScopedHookCall&) = delete;

    bool ShouldRun() const noexcept { return active_; }

private:
    HookHandle& handle_;
    bool active_ = false;
    bool counted_ = false;
};

// 基于 MinHook（HDE64 + RIP 重定位 + 线程冻结安全补丁）的通用 Hook 注册、冲突管理与动态物理脱钩引擎
class HookRegistry {
public:
    static bool Initialize();

    // 为指定 Mod 注册 Hook（startEnabled=false 时仅准备跳板并记录原始字节，不修改宿主入口，
    // 待后续 SetHookEnabled(true) 时再按需物理挂钩，实现闲置零开销）
    static bool RegisterHook(
        const char* modId,
        const char* hookName,
        void* target,
        void* detour,
        HookHandle& outHandle,
        HookPolicy policy = HookPolicy::Exclusive,
        bool startEnabled = false);

    // 运行时按单 Hook 粒度动态物理启用或禁用（当同一 target 下无活跃 Hook 时通过 MH_DisableHook
    // 完全还原宿主原始函数入口字节，关闭后零 Hook 执行开销；禁止在自身 Detour 栈帧内调用）
    static bool SetHookEnabled(HookHandle& handle, bool enabled, uint32_t drainTimeoutMs = 200);

    // 运行时按 Mod 粒度批量物理启用或禁用其全部已注册 Hook（用于 Mod 开关 / 热卸载）
    static void SetModHooksEnabled(const char* modId, bool enabled, uint32_t drainTimeoutMs = 200);

    // 按 Mod 停用并两阶段安全排空其全部 Hook（先恢复入口字节 -> 等在途调用归零 -> 可选释放跳板）
    static void DisableModHooks(const char* modId, bool removeTrampolines, uint32_t drainTimeoutMs = 500);

    // 停用并清理全部 Mod 的 Hook（进程退出期由 isProcessTerminating 控制是否释放跳板）
    static void ShutdownAll(bool isProcessTerminating);

    static size_t ActiveHookCount() noexcept;
    static size_t RegisteredHookCount() noexcept;

    // 供 SignatureResolver 查询已 Hook 目标的原始字节（防止前序 Mod 写入跳板后导致后置 Chainable Mod 失配）
    static bool ReadOriginalBytes(const void* target, uint8_t* outBuf, size_t maxLen, size_t& outLen) noexcept;
    static void ForEachHookedTarget(void (*visitor)(void* target, const uint8_t* origBytes, size_t origLen, void* ctx), void* ctx) noexcept;
};

} // namespace somf
