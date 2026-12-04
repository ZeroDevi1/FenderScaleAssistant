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

    // 1. 解析签名、验证 ABI 契约并安装 Hook；任何致命失配需内部回滚并返回 Skipped/Failed
    virtual ModActivationResult Activate(const ModContext& ctx) = 0;

    // 2. 当框架状态文件更新时回调（Mod 可在此处将自己的配置打包为单个 atomic 热路径快照）
    virtual void OnStateChanged(const StateSnapshot& state) = 0;

    // 3. 在 HookRegistry 已恢复入口字节并排空在途调用后执行（安全释放缓存、资源）
    virtual void OnPostDisable(bool isProcessTerminating) {
        (void)isProcessTerminating;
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
