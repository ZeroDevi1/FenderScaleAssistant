#include "somf/diagnostics.h"
#include "somf/mod_api.h"
#include "somf/state_store.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <windows.h>

namespace {

constexpr int32_t kCclModuleLoad = 1;
constexpr int32_t kCclModuleUnload = 2;

HMODULE g_selfModule = nullptr;
std::atomic<bool> g_moduleInitialized{false};
std::atomic<bool> g_modulePinned{false};

void ShutdownModule(bool isProcessTerminating) {
    if (!isProcessTerminating && g_modulePinned.load(std::memory_order_acquire)) {
        somf::Diagnostics::Log("Ignoring post-scan CCL unload while framework DLL is pinned.");
        return;
    }
    if (!g_moduleInitialized.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    somf::ModManager::ShutdownAll(isProcessTerminating);
    somf::StateStore::Stop(isProcessTerminating);
    somf::Diagnostics::Shutdown();
}

void OnProcessAtExit() {
    // 宿主正常退出时先于 DLL_PROCESS_DETACH(lpReserved!=nullptr) 触发，允许完整排空清理
    ShutdownModule(true);
}

void InitializeModule() {
    if (g_moduleInitialized.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    somf::StateStore::Start(g_selfModule);
    const int activeMods = somf::ModManager::ActivateAll();
    if (activeMods > 0) {
        // Studio Pro 扫描完无原生 CCL 类工厂的扩展 DLL 后会立即尝试卸载；
        // 仅当至少一个 Mod 经 AOB + ABI 校验激活后才锁定 DLL 常驻，并在退出时经 atexit 收尾。
        HMODULE pinned = nullptr;
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&InitializeModule),
                &pinned)) {
            g_modulePinned.store(true, std::memory_order_release);
            std::atexit(&OnProcessAtExit);
            somf::Diagnostics::Log("Framework DLL pinned for host process lifetime.");
        } else {
            somf::Diagnostics::Log("Failed to pin framework DLL; shutting down hooks for safety.");
            somf::ModManager::ShutdownAll(false);
        }
    }
}

} // namespace

// CCL 5.2 (ABI 28) 模块生命周期入口，由 cclsystem.dll 调用
extern "C" __declspec(dllexport) bool CCLModuleMain(void* /*moduleHandle*/, int32_t reason) {
    if (reason == kCclModuleLoad) {
        InitializeModule();
    } else if (reason == kCclModuleUnload) {
        ShutdownModule(false);
    }
    return true;
}

// UI 与脚本命令由同扩展下的 scripts/studioonemodframework.package 注册
extern "C" __declspec(dllexport) void* CCLGetClassFactory() {
    return nullptr;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_selfModule = hModule;
        DisableThreadLibraryCalls(hModule);
    } else if (reason == DLL_PROCESS_DETACH) {
        ShutdownModule(lpReserved != nullptr);
    }
    return TRUE;
}
