#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <windows.h>

namespace somf {

// 通用键值配置快照，供各 Mod 在 OnStateChanged 中读取并按需打包到自己的热路径原子变量
class StateSnapshot {
public:
    explicit StateSnapshot(const std::unordered_map<std::string, std::string>& kv) noexcept
        : kv_(kv) {}

    bool Has(const std::string& key) const noexcept;
    bool GetBool(const std::string& key, bool fallback = false) const noexcept;
    int GetInt(const std::string& key, int minVal, int maxVal, int fallback) const noexcept;
    uint32_t GetHexU32(const std::string& key, uint32_t fallback) const noexcept;
    std::string GetString(const std::string& key, const std::string& fallback = {}) const;

private:
    const std::unordered_map<std::string, std::string>& kv_;
};

// 框架统一状态存储与文件监听（自动迁移旧 FenderScaleAssistant.state）
class StateStore {
public:
    using Listener = std::function<void(const StateSnapshot& snapshot, bool changed)>;

    static bool Start(HMODULE selfModule);
    static void Stop(bool isProcessTerminating = false);

    static std::wstring GetExtensionDir();
    static std::wstring GetSettingsDir();

    static void Subscribe(Listener listener);
    static void DispatchCurrentSnapshotTo(const Listener& listener);

    static bool GetBool(const std::string& key, bool fallback = false);
    static int GetInt(const std::string& key, int minVal, int maxVal, int fallback);
    static uint32_t GetHexU32(const std::string& key, uint32_t fallback);
    static std::string GetString(const std::string& key, const std::string& fallback = {});

private:
    static std::wstring ResolveExtensionDir(HMODULE selfModule);
    static std::wstring ResolveSettingsDir(HMODULE selfModule);
    static bool ReloadStateFile(bool triggerRepaintOnChange);
    static DWORD WINAPI WatcherThreadProc(LPVOID param);
};

} // namespace somf
