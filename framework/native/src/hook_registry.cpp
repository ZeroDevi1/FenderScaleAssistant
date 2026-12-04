#include "somf/hook_registry.h"

#include "somf/diagnostics.h"
#include "MinHook.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <windows.h>

namespace somf {

namespace {

struct RegisteredEntry {
    uint32_t id = 0;
    std::string modId;
    std::string hookName;
    void* target = nullptr;
    void* detour = nullptr;
    HookPolicy policy = HookPolicy::Exclusive;
    HookHandle* handle = nullptr;
    bool active = false;
};

struct TargetChain {
    void* target = nullptr;
    void* baseTrampoline = nullptr; // MinHook 生成的原始函数跳板
    void* currentHeadDetour = nullptr;
    HookPolicy policy = HookPolicy::Exclusive;
    uint8_t originalBytes[128] = {};
    size_t originalBytesLen = 0;
    std::vector<RegisteredEntry*> stack; // index 0 最先注册（调用 baseTrampoline），back() 为当前链头
};

std::mutex g_registryMutex;
bool g_minHookInitialized = false;
uint32_t g_nextHookId = 1;
std::vector<std::unique_ptr<RegisteredEntry>> g_entries;
std::unordered_map<void*, TargetChain> g_chains;

void DrainHandles(const std::vector<HookHandle*>& handles, uint32_t timeoutMs) noexcept {
    const uint32_t stepMs = 5;
    const uint32_t maxIters = (timeoutMs + stepMs - 1) / stepMs;
    for (uint32_t iter = 0; iter < maxIters; ++iter) {
        uint32_t totalInFlight = 0;
        for (HookHandle* h : handles) {
            if (h) {
                totalInFlight += h->inFlight.load(std::memory_order_acquire);
            }
        }
        if (totalInFlight == 0) {
            return;
        }
        Sleep(stepMs);
    }
}

// 重新链接某目标地址的底层 MinHook 跳板至链头
bool RebindTargetHeadLocked(TargetChain& chain) {
    if (chain.stack.empty()) {
        return true;
    }

    // 刷新链上所有节点的 nextFn：node[0] -> baseTrampoline, node[i] -> node[i-1]->detour
    for (size_t i = 0; i < chain.stack.size(); ++i) {
        void* next = (i == 0) ? chain.baseTrampoline : chain.stack[i - 1]->detour;
        chain.stack[i]->handle->nextFn.store(next, std::memory_order_release);
    }

    void* desiredHead = chain.stack.back()->detour;
    if (desiredHead == chain.currentHeadDetour) {
        return true;
    }

    // 若已挂过旧链头，需先安全停用并移除，再挂新链头（保持原子性与正确原跳板）
    if (chain.currentHeadDetour != nullptr) {
        MH_DisableHook(chain.target);
        MH_RemoveHook(chain.target);
        chain.baseTrampoline = nullptr;
        chain.currentHeadDetour = nullptr;
    }

    void* newTrampoline = nullptr;
    const MH_STATUS createSt = MH_CreateHook(chain.target, desiredHead, &newTrampoline);
    if (createSt != MH_OK) {
        Diagnostics::LogFormat("HookRegistry: MH_CreateHook failed (%d) on target 0x%p.",
                               static_cast<int>(createSt), chain.target);
        return false;
    }

    chain.baseTrampoline = newTrampoline;
    chain.stack[0]->handle->nextFn.store(newTrampoline, std::memory_order_release);

    const MH_STATUS enableSt = MH_EnableHook(chain.target);
    if (enableSt != MH_OK) {
        MH_RemoveHook(chain.target);
        chain.baseTrampoline = nullptr;
        Diagnostics::LogFormat("HookRegistry: MH_EnableHook failed (%d) on target 0x%p.",
                               static_cast<int>(enableSt), chain.target);
        return false;
    }

    chain.currentHeadDetour = desiredHead;
    return true;
}

} // namespace

bool HookRegistry::Initialize() {
    std::lock_guard<std::mutex> lock(g_registryMutex);
    if (g_minHookInitialized) {
        return true;
    }
    const MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        Diagnostics::LogFormat("HookRegistry: MH_Initialize failed (%d).", static_cast<int>(st));
        return false;
    }
    g_minHookInitialized = true;
    return true;
}

bool HookRegistry::RegisterHook(
    const char* modId,
    const char* hookName,
    void* target,
    void* detour,
    HookHandle& outHandle,
    HookPolicy policy) {
    if (!modId || !hookName || !target || !detour) {
        return false;
    }

    std::lock_guard<std::mutex> lock(g_registryMutex);
    if (!g_minHookInitialized) {
        if (MH_Initialize() != MH_OK) {
            return false;
        }
        g_minHookInitialized = true;
    }

    auto& chain = g_chains[target];
    if (!chain.stack.empty()) {
        if (chain.policy == HookPolicy::Exclusive || policy == HookPolicy::Exclusive) {
            Diagnostics::LogFormat(
                "HookRegistry CONFLICT: mod '%s' attempted to hook '%s' (0x%p), already owned exclusively by mod '%s' ('%s').",
                modId, hookName, target,
                chain.stack.front()->modId.c_str(),
                chain.stack.front()->hookName.c_str());
            return false;
        }
        for (const auto* existing : chain.stack) {
            if (existing->detour == detour) {
                Diagnostics::LogFormat("HookRegistry: duplicate detour registration for '%s' on 0x%p.", hookName, target);
                return false;
            }
        }
    } else {
        chain.target = target;
        chain.policy = policy;
        // 首次 Hook 前快照原始前 128 字节，供后置 Chainable Mod 的 AOB 扫描透明比对
        std::memcpy(chain.originalBytes, target, sizeof(chain.originalBytes));
        chain.originalBytesLen = sizeof(chain.originalBytes);
    }

    auto entry = std::make_unique<RegisteredEntry>();
    entry->id = g_nextHookId++;
    entry->modId = modId;
    entry->hookName = hookName;
    entry->target = target;
    entry->detour = detour;
    entry->policy = policy;
    entry->handle = &outHandle;
    entry->active = true;

    outHandle.id = entry->id;
    outHandle.target = target;
    outHandle.detour = detour;
    outHandle.inFlight.store(0, std::memory_order_release);
    outHandle.enabled.store(true, std::memory_order_release);

    RegisteredEntry* raw = entry.get();
    chain.stack.push_back(raw);

    if (!RebindTargetHeadLocked(chain)) {
        chain.stack.pop_back();
        outHandle.enabled.store(false, std::memory_order_release);
        outHandle.id = 0;
        outHandle.target = nullptr;
        outHandle.detour = nullptr;
        outHandle.nextFn.store(nullptr, std::memory_order_release);
        if (chain.stack.empty()) {
            g_chains.erase(target);
        } else {
            // 尽力恢复原链头
            RebindTargetHeadLocked(chain);
        }
        return false;
    }

    g_entries.push_back(std::move(entry));
    Diagnostics::LogFormat("HookRegistry: [%s] hooked '%s' @ 0x%p (chain depth=%zu).",
                           modId, hookName, target, chain.stack.size());
    return true;
}

void HookRegistry::DisableModHooks(const char* modId, bool removeTrampolines, uint32_t drainTimeoutMs) {
    if (!modId) {
        return;
    }

    std::vector<HookHandle*> toDrain;
    std::vector<void*> fullyEmptiedTargets;

    {
        std::lock_guard<std::mutex> lock(g_registryMutex);
        if (!g_minHookInitialized) {
            return;
        }

        // Phase 1: 停用逻辑门控 + 从链中移除并恢复入口字节（暂不释放跳板，避免在途调用 UAF）
        for (auto& [target, chain] : g_chains) {
            bool modified = false;
            auto it = chain.stack.begin();
            while (it != chain.stack.end()) {
                RegisteredEntry* e = *it;
                if (e->modId == modId && e->active) {
                    e->active = false;
                    e->handle->enabled.store(false, std::memory_order_release);
                    toDrain.push_back(e->handle);
                    it = chain.stack.erase(it);
                    modified = true;
                } else {
                    ++it;
                }
            }

            if (modified) {
                if (chain.stack.empty()) {
                    MH_DisableHook(target);
                    chain.currentHeadDetour = nullptr;
                    fullyEmptiedTargets.push_back(target);
                } else {
                    RebindTargetHeadLocked(chain);
                }
            }
        }
    }

    // Phase 2: 在锁外排空所有已停用 Hook 的在途调用
    if (!toDrain.empty()) {
        DrainHandles(toDrain, drainTimeoutMs);
    }

    // Phase 3: 仅在调用方允许且确认无在途调用时释放底层跳板
    if (removeTrampolines && !fullyEmptiedTargets.empty()) {
        bool anyStillInFlight = false;
        for (HookHandle* h : toDrain) {
            if (h && h->inFlight.load(std::memory_order_acquire) > 0) {
                anyStillInFlight = true;
                break;
            }
        }
        if (!anyStillInFlight) {
            std::lock_guard<std::mutex> lock(g_registryMutex);
            for (void* target : fullyEmptiedTargets) {
                auto it = g_chains.find(target);
                if (it != g_chains.end() && it->second.stack.empty()) {
                    MH_RemoveHook(target);
                    g_chains.erase(it);
                }
            }
        } else {
            Diagnostics::LogFormat("HookRegistry: skipped trampoline free for mod '%s' due to in-flight calls.", modId);
        }
    }
}

void HookRegistry::ShutdownAll(bool isProcessTerminating) {
    std::vector<HookHandle*> allHandles;
    {
        std::lock_guard<std::mutex> lock(g_registryMutex);
        if (!g_minHookInitialized) {
            return;
        }
        for (auto& e : g_entries) {
            if (e->active) {
                e->active = false;
                e->handle->enabled.store(false, std::memory_order_release);
                allHandles.push_back(e->handle);
            }
        }
        // 进程正常卸载时批量禁用入口字节（进程强制终止期跳过线程冻结以免死锁于 Loader Lock）
        if (!isProcessTerminating) {
            MH_DisableHook(MH_ALL_HOOKS);
        }
    }

    if (!isProcessTerminating) {
        DrainHandles(allHandles, 500);
        bool anyInFlight = false;
        for (HookHandle* h : allHandles) {
            if (h && h->inFlight.load(std::memory_order_acquire) > 0) {
                anyInFlight = true;
                break;
            }
        }
        std::lock_guard<std::mutex> lock(g_registryMutex);
        if (!anyInFlight) {
            MH_Uninitialize();
            g_minHookInitialized = false;
        } else {
            Diagnostics::Log("HookRegistry::ShutdownAll: deferred MH_Uninitialize due to active in-flight detour.");
        }
        g_chains.clear();
        g_entries.clear();
    }
}

size_t HookRegistry::ActiveHookCount() noexcept {
    std::lock_guard<std::mutex> lock(g_registryMutex);
    size_t count = 0;
    for (const auto& e : g_entries) {
        if (e->active) {
            ++count;
        }
    }
    return count;
}

bool HookRegistry::ReadOriginalBytes(const void* target, uint8_t* outBuf, size_t maxLen, size_t& outLen) noexcept {
    outLen = 0;
    if (!target || !outBuf || maxLen == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_registryMutex);
    auto it = g_chains.find(const_cast<void*>(target));
    if (it == g_chains.end() || it->second.originalBytesLen == 0) {
        return false;
    }
    const size_t n = (maxLen < it->second.originalBytesLen) ? maxLen : it->second.originalBytesLen;
    std::memcpy(outBuf, it->second.originalBytes, n);
    outLen = n;
    return true;
}

void HookRegistry::ForEachHookedTarget(
    void (*visitor)(void* target, const uint8_t* origBytes, size_t origLen, void* ctx),
    void* ctx) noexcept {
    if (!visitor) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_registryMutex);
    for (const auto& [target, chain] : g_chains) {
        if (chain.originalBytesLen > 0) {
            visitor(target, chain.originalBytes, chain.originalBytesLen, ctx);
        }
    }
}

} // namespace somf
