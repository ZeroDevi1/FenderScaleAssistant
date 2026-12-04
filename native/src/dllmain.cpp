#include "scale_hooks.h"
#include "state_sync.h"

#include <atomic>
#include <cstdint>
#include <windows.h>

namespace {

constexpr int32_t kCclModuleLoad = 1;
constexpr int32_t kCclModuleUnload = 2;

HMODULE g_selfModule = nullptr;
std::atomic<bool> g_moduleInitialized{false};
std::atomic<bool> g_modulePinned{false};

void InitializeModule() {
    if (g_moduleInitialized.exchange(true)) {
        return;
    }
    fsa::StateSync::Start(g_selfModule);
    if (fsa::ScaleHooks::Install()) {
        // Studio Pro 在扫描完无 CCL 类工厂的扩展 DLL 后会立即调用 CCLModuleMain(2)+FreeLibrary。
        // 仅当宿主版本、签名校验与 Hook 安装全部成功时，锁定模块常驻内存至宿主进程退出。
        HMODULE pinned = nullptr;
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&InitializeModule),
                &pinned)) {
            g_modulePinned.store(true, std::memory_order_release);
            fsa::StateSync::Log("Module pinned for Studio Pro process lifetime.");
        } else {
            fsa::StateSync::Log("Failed to pin module; uninstalling hooks for safety.");
            fsa::ScaleHooks::Uninstall();
        }
    }
}

void ShutdownModule(bool isProcessExit) {
    if (!isProcessExit && g_modulePinned.load(std::memory_order_acquire)) {
        fsa::StateSync::Log("Ignoring post-scan CCL unload while module is pinned.");
        return;
    }
    if (!g_moduleInitialized.exchange(false)) {
        return;
    }
    fsa::ScaleHooks::Uninstall();
    fsa::StateSync::Stop();
}

} // namespace

// CCL 5.2 (ABI 28) 模块生命周期入口，由 cclsystem.dll 调用
extern "C" __declspec(dllexport) bool CCLModuleMain(void* /*moduleHandle*/, int32_t reason) {
    if (reason == kCclModuleLoad) {
        InitializeModule();
    } else if (reason == kCclModuleUnload) {
        ShutdownModule(false);
    }
    // 即使版本不匹配未安装 Hook，也返回 true 避免宿主标记扩展异常
    return true;
}

// 无需暴露原生 CCL 类工厂（UI 与命令由同扩展下的 scripts/*.package 注册）
extern "C" __declspec(dllexport) void* CCLGetClassFactory() {
    return nullptr;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (reason == DLL_PROCESS_DETACH && lpReserved == nullptr) {
        ShutdownModule(true);
    }
    return TRUE;
}
