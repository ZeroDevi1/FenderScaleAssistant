#include "somf/mod_api.h"

#include <algorithm>
#include <atomic>
#include <mutex>

namespace somf {

namespace {

constexpr wchar_t kBaselineFileVersion[] = L"8.2.0.114903";

std::vector<ModFactoryFn>& FactoryRegistry() {
    static std::vector<ModFactoryFn> s_factories;
    return s_factories;
}

std::mutex g_modMutex;
std::vector<std::unique_ptr<IMod>> g_activeMods;
std::atomic<bool> g_managerActive{false};

} // namespace

void ModManager::RegisterFactory(ModFactoryFn factory) {
    if (factory) {
        FactoryRegistry().push_back(factory);
    }
}

int ModManager::ActivateAll() {
    if (g_managerActive.load(std::memory_order_acquire)) {
        return static_cast<int>(g_activeMods.size());
    }

    HMODULE hostModule = GetModuleHandleW(nullptr);
    if (!hostModule) {
        Diagnostics::Log("ModManager::ActivateAll: GetModuleHandleW(nullptr) failed.");
        return 0;
    }

    HostBinaryInfo hostInfo = HostBridge::QueryHostBinaryInfo(hostModule, kBaselineFileVersion);
    Diagnostics::LogFormat(
        "Studio One Mod Framework starting on %s (version=%s, mode=%s).",
        hostInfo.exeName.empty() ? "<unknown>" : hostInfo.exeName.c_str(),
        hostInfo.fileVersion.empty() ? "<unknown>" : hostInfo.fileVersion.c_str(),
        hostInfo.isBaseline ? "baseline" : "cross-version AOB+ABI");

    PeModuleView hostPe{};
    if (!SignatureResolver::ParsePeModule(hostModule, hostPe)) {
        Diagnostics::Log("ModManager::ActivateAll: failed to parse host PE; aborting activation.");
        return 0;
    }

    PeModuleView cclGuiPe{};
    bool hasCclGui = false;
    if (HMODULE cclGui = GetModuleHandleW(L"cclgui.dll")) {
        hasCclGui = SignatureResolver::ParsePeModule(cclGui, cclGuiPe);
    }

    if (!HookRegistry::Initialize()) {
        Diagnostics::Log("ModManager::ActivateAll: HookRegistry initialization failed.");
        return 0;
    }

    ModContext ctx{};
    ctx.hostPe = &hostPe;
    ctx.cclGuiPe = hasCclGui ? &cclGuiPe : nullptr;
    ctx.hostInfo = hostInfo;

    std::vector<std::unique_ptr<IMod>> candidates;
    for (ModFactoryFn factory : FactoryRegistry()) {
        if (auto mod = factory()) {
            candidates.push_back(std::move(mod));
        }
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
        if (a->Priority() != b->Priority()) {
            return a->Priority() < b->Priority();
        }
        return std::string(a->Id()) < std::string(b->Id());
    });

    int activatedCount = 0;
    int totalHooks = 0;

    {
        std::lock_guard<std::mutex> lock(g_modMutex);
        g_activeMods.clear();

        for (auto& mod : candidates) {
            const char* id = mod->Id();
            const char* name = mod->DisplayName();
            ModActivationResult res = mod->Activate(ctx);

            ModHealthRecord rec{};
            rec.modId = id ? id : "";
            rec.displayName = name ? name : "";
            rec.status = res.status;
            rec.installedHooks = res.installedHooks;
            rec.abiChecksPassed = res.abiChecksPassed;
            rec.abiChecksTotal = res.abiChecksTotal;
            rec.detail = res.detail;
            Diagnostics::ReportModHealth(rec);

            Diagnostics::LogFormat(
                "Mod [%s] (%s): status=%s, hooks=%d, abi=%d/%d%s%s",
                rec.modId.c_str(), rec.displayName.c_str(),
                Diagnostics::StatusToString(rec.status),
                rec.installedHooks, rec.abiChecksPassed, rec.abiChecksTotal,
                rec.detail.empty() ? "" : " - ",
                rec.detail.c_str());

            if (res.status == ModHealthStatus::Active || res.status == ModHealthStatus::Degraded) {
                ++activatedCount;
                totalHooks += res.installedHooks;
                g_activeMods.push_back(std::move(mod));
            } else {
                // 故障隔离：确保未成功激活的 Mod 不残留任何 Hook
                HookRegistry::DisableModHooks(id, true, 100);
            }
        }
    }

    Diagnostics::WriteHealthReportFile();

    if (activatedCount == 0) {
        HookRegistry::ShutdownAll(false);
        Diagnostics::Log("ModManager: 0 mods activated; native hooks stay disabled.");
        return 0;
    }

    g_managerActive.store(true, std::memory_order_release);

    // 统一订阅配置变更并分发至所有激活 Mod；若框架总开关或单个 Mod 被关闭，框架层兜底确保物理脱钩
    StateStore::Subscribe([](const StateSnapshot& snap, bool changed) {
        size_t activeHooks = 0;
        {
            std::lock_guard<std::mutex> lock(g_modMutex);
            for (auto& mod : g_activeMods) {
                mod->OnStateChanged(snap);
                if (!mod->IsEnabledInState(snap) && !mod->DeferHookDisableOnUnload()) {
                    HookRegistry::SetModHooksEnabled(mod->Id(), false, 200);
                }
            }
        }
        activeHooks = HookRegistry::ActiveHookCount();
        if (changed) {
            Diagnostics::LogFormat(
                "ModManager state sync: master=%d, activeHooks=%zu/%zu.",
                snap.GetBool("somf_master_enabled", true) ? 1 : 0,
                activeHooks,
                HookRegistry::RegisteredHookCount());
        }
    });

    Diagnostics::LogFormat(
        "ModManager active: %d/%zu mods registered, %d hooks prepared (%zu currently patched).",
        activatedCount, candidates.size(), totalHooks, HookRegistry::ActiveHookCount());
    if (HookRegistry::ActiveHookCount() > 0) {
        HostBridge::RequestHostRepaint();
    }
    return activatedCount;
}

void ModManager::ShutdownAll(bool isProcessTerminating) {
    if (!g_managerActive.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    // Phase 1 & 2: 停用全部入口字节并排空在途 Detour 调用（非进程强退期安全释放跳板）
    HookRegistry::ShutdownAll(isProcessTerminating);

    // Phase 3: 在确认无活跃 Detour 后执行各 Mod 清理回调与 UI 派发器关闭
    {
        std::lock_guard<std::mutex> lock(g_modMutex);
        for (auto it = g_activeMods.rbegin(); it != g_activeMods.rend(); ++it) {
            (*it)->OnPostDisable(isProcessTerminating);
        }
        g_activeMods.clear();
    }

    HostBridge::ShutdownUiDispatcher(isProcessTerminating);
    Diagnostics::Log("ModManager: all mods shut down cleanly.");
}

bool ModManager::IsActive() noexcept {
    return g_managerActive.load(std::memory_order_acquire);
}

} // namespace somf
