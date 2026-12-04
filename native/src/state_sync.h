#pragma once

#include <string>
#include <windows.h>

namespace fsa {

// 管理与 JS 扩展共享的开关状态、文件监听、日志及宿主窗口重绘
class StateSync {
public:
    static bool Start(HMODULE selfModule);
    static void Stop();

    static bool IsFollowScaleEnabled() noexcept;
    static bool IsRootMarkEnabled() noexcept;
    static bool IsLightRollEnabled() noexcept;

    static void RequestHostRepaint();
    static void Log(const char* message);
    static void LogFormat(const char* fmt, ...);

private:
    static std::wstring ResolveSettingsDir(HMODULE selfModule);
    static bool ReloadStateFile(bool triggerRepaintOnChange);
    static DWORD WINAPI WatcherThreadProc(LPVOID param);
};

} // namespace fsa
