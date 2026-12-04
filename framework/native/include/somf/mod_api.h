#pragma once

#include "diagnostics.h"
#include "hook_registry.h"
#include "host_bridge.h"
#include "signature_resolver.h"
#include "state_store.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace somf {

struct ModContext {
    const PeModuleView* hostPe = nullptr;
    const PeModuleView* cclGuiPe = nullptr; // 可为 nullptr（若宿主尚未加载或无此模块）
    HostBinaryInfo hostInfo;
};

struct ModActivationResult {
    ModHealthStatus status = ModHealthStatus::Skipped;
    int installedHooks = 0;
    int abiChecksPassed = 0;
    int abiChecksTotal = 0;
    std::string detail;
};

// 所有独立 Native Mod 必须实现的标准接口
// 新增功能只需在 mods/<id>/native/ 下实现 IMod 并使用 SOMF_REGISTER_MOD 宏，无需改动 Loader 或框架核心
class IMod {
public:
    virtual ~IMod() = default;

    virtual const char* Id() const noexcept = 0;
    virtual const char* DisplayName() const noexcept = 0;
    virtual int Priority() const noexcept { return 100; }

    // 1. 解析签名、验证 ABI 契约并注册 Hook（默认待机态注册，不立即修改宿主入口）
    virtual ModActivationResult Activate(const ModContext& ctx) = 0;

    // 2. 当框架状态文件更新时回调（Mod 可在此处更新原子快照并按需动态启停自己的 Hook）
    virtual void OnStateChanged(const StateSnapshot& state) = 0;

    // 2b. 若某 Mod 在关闭/卸载前需要一次短暂的宿主视觉还原（如恢复改色光标），可返回 true
    //     并自行在还原结束后调用 HookRegistry::SetModHooksEnabled(Id(), false)；
    //     默认返回 false，由 ModManager 立即物理脱钩以保证关闭后零 Hook 执行。
    virtual bool DeferHookDisableOnUnload() const noexcept {
        return false;
    }

    // 3. 在 HookRegistry 已恢复入口字节并排空在途调用后执行（安全释放缓存、资源）
    virtual void OnPostDisable(bool isProcessTerminating) {
        (void)isProcessTerminating;
    }

    // 辅助：根据通用约定（somf_master_enabled & mod_<id_underscored>_enabled）判断本 Mod 当前是否启用
    bool IsEnabledInState(const StateSnapshot& state) const noexcept {
        if (!state.GetBool("somf_master_enabled", true)) {
            return false;
        }
        const char* id = Id();
        if (!id || !*id) {
            return true;
        }
        std::string key = "mod_";
        for (const char* p = id; *p; ++p) {
            key.push_back((*p == '-') ? '_' : *p);
        }
        key += "_enabled";
        return state.GetBool(key, true);
    }
};

using ModFactoryFn = std::unique_ptr<IMod> (*)();

class ModManager {
public:
    static void RegisterFactory(ModFactoryFn factory);

    // 启动并激活所有已注册 Mod，返回成功激活（Active / Degraded）的 Mod 数量
    static int ActivateAll();

    // 两阶段安全停用与清理所有 Mod
    static void ShutdownAll(bool isProcessTerminating);

    static bool IsActive() noexcept;
};

// 静态自注册助手：让各 Mod 编译单元在程序加载阶段自动接入 ModManager
struct ModAutoRegistrar {
    explicit ModAutoRegistrar(ModFactoryFn factory) {
        ModManager::RegisterFactory(factory);
    }
};

} // namespace somf

#define SOMF_CONCAT_IMPL(a, b) a##b
#define SOMF_CONCAT(a, b) SOMF_CONCAT_IMPL(a, b)

#define SOMF_REGISTER_MOD(ModClass)                                                                    \
    namespace {                                                                                        \
    ::std::unique_ptr<::somf::IMod> SOMF_CONCAT(SomfCreateMod_, __LINE__)() {                          \
        return ::std::make_unique<ModClass>();                                                         \
    }                                                                                                  \
    const ::somf::ModAutoRegistrar SOMF_CONCAT(g_somfAutoRegistrar_, __LINE__)(                        \
        &SOMF_CONCAT(SomfCreateMod_, __LINE__));                                                       \
    }
