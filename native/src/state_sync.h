#pragma once

#include <cstdint>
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
    static bool IsOutOfScaleAlertEnabled() noexcept;
    static int GetScaleDegreeMode() noexcept;       // 0=关闭, 1=数字(1-7), 2=罗马数字(I-VII)
    static int GetScaleSource() noexcept;           // 0=宿主调式, 1=锁定自定义音阶, 2=跟随和弦轨
    static int GetCustomRoot() noexcept;            // 0..11 (C..B)
    static uint16_t GetCustomScaleMask() noexcept;  // 12-bit scale mask (bit 0 = root)
    static int GetPianoRollTheme() noexcept;        // 0=原生深色, 1=Cubase浅灰, 2=护眼暖灰, 3=高对比浅色
    static bool IsLockPlayheadBarOnTempoEnabled() noexcept;
    static int GetAutoPinMode() noexcept;           // 0=关闭, 1=仅乐器默认独立窗口, 2=乐器与效果器均默认独立窗口

    // 单次原子加载打包渲染热路径全部状态，减少逐帧/逐音符 Hook 的原子开销
    struct RenderState {
        bool followScale = false;
        bool rootMark = false;
        bool outOfScaleAlert = false;
        int scaleDegreeMode = 0;
        int scaleSource = 0;
        int customRoot = 0;
        int pianoRollTheme = 0;
        uint16_t customScaleMask = 0x0AB5;
    };
    static RenderState GetRenderState() noexcept;

    static void RequestHostRepaint();
    static bool IsFileLoggingEnabled() noexcept;
    static void Log(const char* message);
    static void LogFormat(const char* fmt, ...);

private:
    static std::wstring ResolveExtensionDir(HMODULE selfModule);
    static std::wstring ResolveSettingsDir(HMODULE selfModule);
    static bool DetectLoggingEnabled(const std::wstring& extDir, const std::wstring& settingsDir) noexcept;
    static bool ReloadStateFile(bool triggerRepaintOnChange);
    static DWORD WINAPI WatcherThreadProc(LPVOID param);
};

} // namespace fsa
