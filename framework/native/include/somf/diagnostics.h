#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

namespace somf {

enum class ModHealthStatus : uint8_t {
    Registered = 0,
    Active,
    Degraded,   // 部分能力激活，部分可选 ABI/签名跳过
    Skipped,    // ABI 或签名不匹配，安全跳过未注入
    Disabled,   // 已被用户或生命周期主动停用
    Failed,     // Hook 安装或初始化异常并已回滚
};

struct ModHealthRecord {
    std::string modId;
    std::string displayName;
    ModHealthStatus status = ModHealthStatus::Registered;
    int installedHooks = 0;
    int abiChecksPassed = 0;
    int abiChecksTotal = 0;
    std::string detail;
};

// 框架统一诊断与零开销日志子系统
class Diagnostics {
public:
    static void Initialize(const std::wstring& extensionDir, const std::wstring& settingsDir);
    static void Shutdown();

    static bool IsFileLoggingEnabled() noexcept;
    static void Log(const char* message);
    static void LogFormat(const char* fmt, ...);

    // 记录每个 Mod 的激活/降级/失败状态，用于故障隔离与排错报告
    static void ReportModHealth(const ModHealthRecord& record);
    static std::vector<ModHealthRecord> SnapshotHealth();
    static void WriteHealthReportFile();

    static const char* StatusToString(ModHealthStatus status) noexcept;
};

} // namespace somf
