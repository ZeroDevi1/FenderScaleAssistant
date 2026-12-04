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

// RAII 守卫：在每个 Detour 入口构造，自动维护在途调用计数以保证卸载期零 UAF
class ScopedHookCall {
public:
    explicit ScopedHookCall(HookHandle& handle) noexcept
        : handle_(handle), active_(handle.enabled.load(std::memory_order_acquire)) {
        handle_.inFlight.fetch_add(1, std::memory_order_acq_rel);
        // 双重读取：避免在 enabled 变为 false 的临界窗口进入业务逻辑
        if (active_) {
            active_ = handle_.enabled.load(std::memory_order_acquire);
        }
    }

    ~ScopedHookCall() noexcept {
        handle_.inFlight.fetch_sub(1, std::memory_order_release);
    }

    ScopedHookCall(const ScopedHookCall&) = delete;
    ScopedHookCall& operator=(const ScopedHookCall&) = delete;

    bool ShouldRun() const noexcept { return active_; }

private:
    HookHandle& handle_;
    bool active_ = false;
};

// 基于 MinHook（HDE64 + RIP 重定位 + 线程冻结安全补丁）的通用 Hook 注册与冲突管理引擎
class HookRegistry {
public:
    static bool Initialize();

    // 为指定 Mod 注册并启用 Hook（失败自动回滚，冲突记录诊断信息）
    static bool RegisterHook(
        const char* modId,
        const char* hookName,
        void* target,
        void* detour,
        HookHandle& outHandle,
        HookPolicy policy = HookPolicy::Exclusive);

    // 按 Mod 停用并两阶段安全排空其全部 Hook（先恢复入口字节 -> 等在途调用归零 -> 可选释放跳板）
    static void DisableModHooks(const char* modId, bool removeTrampolines, uint32_t drainTimeoutMs = 500);

    // 停用并清理全部 Mod 的 Hook（进程退出期由 isProcessTerminating 控制是否释放跳板）
    static void ShutdownAll(bool isProcessTerminating);

    static size_t ActiveHookCount() noexcept;

    // 供 SignatureResolver 查询已 Hook 目标的原始字节（防止前序 Mod 写入跳板后导致后置 Chainable Mod 失配）
    static bool ReadOriginalBytes(const void* target, uint8_t* outBuf, size_t maxLen, size_t& outLen) noexcept;
    static void ForEachHookedTarget(void (*visitor)(void* target, const uint8_t* origBytes, size_t origLen, void* ctx), void* ctx) noexcept;
};

} // namespace somf
