#include "state_sync.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <objbase.h>
#include <shlobj.h>
#include <sstream>
#include <string>

namespace fsa {

namespace {

constexpr wchar_t kStateFileName[] = L"FenderScaleAssistant.state";
constexpr wchar_t kLogFileName[] = L"FenderScaleAssistant.log";
constexpr wchar_t kDisableLogMarkerName[] = L"disable_log";
constexpr wchar_t kSettingsNoLogMarkerName[] = L"FenderScaleAssistant.nolog";

constexpr int kCurrentStateSchema = 5;

std::atomic<bool> g_followScale{false};
std::atomic<bool> g_rootMark{false};
std::atomic<bool> g_outOfScaleAlert{false};
std::atomic<int> g_scaleDegreeMode{0};           // 0=关闭, 1=数字(1-7), 2=罗马数字(I-VII)
std::atomic<int> g_scaleSource{0};               // 0=宿主调式, 1=锁定自定义音阶, 2=跟随和弦轨
std::atomic<int> g_customRoot{0};                // 0..11 (C..B)
std::atomic<uint16_t> g_customScaleMask{0x0AB5}; // 默认 Major (0b101010110101)
std::atomic<int> g_pianoRollTheme{0};            // 0=原生深色, 1=Cubase浅灰, 2=护眼暖灰, 3=高对比浅色
std::atomic<bool> g_lockPlayheadBarOnTempo{true};
std::atomic<int> g_autoPinMode{0};               // 0=关闭, 1=仅乐器, 2=乐器与效果器
std::atomic<uint64_t> g_packedRenderState{static_cast<uint64_t>(0x0AB5u) << 16};
std::atomic<int64_t> g_lastSeq{-1};
std::atomic<bool> g_running{false};
std::atomic<bool> g_loggingEnabled{true};

uint64_t PackRenderStateBits(
    bool followScale,
    bool rootMark,
    bool outOfScaleAlert,
    int scaleDegreeMode,
    int scaleSource,
    int customRoot,
    int pianoRollTheme,
    uint16_t customScaleMask) noexcept {
    uint64_t v = 0;
    if (followScale) v |= (1ull << 0);
    if (rootMark) v |= (1ull << 1);
    if (outOfScaleAlert) v |= (1ull << 2);
    v |= (static_cast<uint64_t>(scaleDegreeMode & 0x3) << 4);
    v |= (static_cast<uint64_t>(scaleSource & 0x3) << 6);
    v |= (static_cast<uint64_t>(customRoot & 0xF) << 8);
    v |= (static_cast<uint64_t>(pianoRollTheme & 0x3) << 12);
    v |= (static_cast<uint64_t>(customScaleMask & 0x0FFFu) << 16);
    return v;
}

std::wstring g_settingsDir;
std::wstring g_stateFilePath;
std::wstring g_logFilePath;

HANDLE g_stopEvent = nullptr;
HANDLE g_dirHandle = INVALID_HANDLE_VALUE;
HANDLE g_watcherThread = nullptr;

std::mutex g_logMutex;

std::string Trim(const std::string& s) {
    size_t start = 0;
    // 剥离 Studio Pro Host.IO.createTextFile 写入的 UTF-8 BOM
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        start = 3;
    }
    const size_t first = s.find_first_not_of(" \t\r\n", start);
    if (first == std::string::npos) {
        return {};
    }
    const size_t last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

BOOL CALLBACK EnumHostWindowProc(HWND hwnd, LPARAM lParam) {
    const DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD windowPid = 0;
    GetWindowThreadProcessId(hwnd, &windowPid);
    if (windowPid == targetPid && IsWindowVisible(hwnd)) {
        // 仅投递异步失效标记，避免跨线程同步等待 WM_PAINT 导致死锁
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    return TRUE;
}

} // namespace

std::wstring StateSync::ResolveExtensionDir(HMODULE selfModule) {
    wchar_t modulePath[MAX_PATH] = {};
    if (selfModule && GetModuleFileNameW(selfModule, modulePath, MAX_PATH) > 0) {
        std::wstring dir(modulePath);
        // <extDir>\plugins\win_x64\FenderScaleAssistant.dll -> 上溯 3 次斜杠得到 <extDir>
        for (int i = 0; i < 3; ++i) {
            const size_t slash = dir.find_last_of(L"\\/");
            if (slash == std::wstring::npos) {
                return {};
            }
            dir.resize(slash);
        }
        return dir;
    }
    return {};
}

bool StateSync::DetectLoggingEnabled(const std::wstring& extDir, const std::wstring& settingsDir) noexcept {
    wchar_t envBuf[16] = {};
    const DWORD envLen = GetEnvironmentVariableW(L"FSA_ENABLE_LOG", envBuf, static_cast<DWORD>(std::size(envBuf)));
    if (envLen > 0 && envLen < std::size(envBuf)) {
        if (_wcsicmp(envBuf, L"1") == 0 || _wcsicmp(envBuf, L"true") == 0 || _wcsicmp(envBuf, L"on") == 0) {
            return true;
        }
        if (_wcsicmp(envBuf, L"0") == 0 || _wcsicmp(envBuf, L"false") == 0 || _wcsicmp(envBuf, L"off") == 0) {
            return false;
        }
    }

    auto fileExists = [](const std::wstring& path) noexcept -> bool {
        if (path.empty()) {
            return false;
        }
        const DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
    };

    if (!extDir.empty() && fileExists(extDir + L"\\" + kDisableLogMarkerName)) {
        return false;
    }
    if (!settingsDir.empty() && fileExists(settingsDir + L"\\" + kSettingsNoLogMarkerName)) {
        return false;
    }
    return true;
}

std::wstring StateSync::ResolveSettingsDir(HMODULE selfModule) {
    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) && appDataPath) {
        std::wstring result(appDataPath);
        CoTaskMemFree(appDataPath);
        result += L"\\Fender\\Studio Pro 8";
        return result;
    }

    // 回退：从 <settings>\Extensions\<id>\plugins\win_x64\<dll> 向上推导 4 层目录
    wchar_t modulePath[MAX_PATH] = {};
    if (selfModule && GetModuleFileNameW(selfModule, modulePath, MAX_PATH) > 0) {
        std::wstring dir(modulePath);
        for (int i = 0; i < 5; ++i) {
            const size_t slash = dir.find_last_of(L"\\/");
            if (slash == std::wstring::npos) {
                break;
            }
            dir.resize(slash);
        }
        return dir;
    }

    return L".";
}

bool StateSync::Start(HMODULE selfModule) {
    if (g_running.exchange(true)) {
        return true;
    }

    const std::wstring extDir = ResolveExtensionDir(selfModule);
    g_settingsDir = ResolveSettingsDir(selfModule);
    g_stateFilePath = g_settingsDir + L"\\" + kStateFileName;
    g_logFilePath = g_settingsDir + L"\\" + kLogFileName;
    g_loggingEnabled.store(DetectLoggingEnabled(extDir, g_settingsDir), std::memory_order_release);

    Log("StateSync starting.");
    ReloadStateFile(false);

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_stopEvent) {
        Log("Failed to create stop event; state watcher disabled.");
        return true;
    }

    g_watcherThread = CreateThread(nullptr, 0, &StateSync::WatcherThreadProc, nullptr, 0, nullptr);
    if (!g_watcherThread) {
        Log("Failed to start watcher thread; dynamic toggle reload disabled.");
        CloseHandle(g_stopEvent);
        g_stopEvent = nullptr;
    }

    return true;
}

void StateSync::Stop() {
    if (!g_running.exchange(false)) {
        return;
    }

    if (g_stopEvent) {
        SetEvent(g_stopEvent);
    }
    if (g_dirHandle != INVALID_HANDLE_VALUE) {
        CancelIoEx(g_dirHandle, nullptr);
    }
    if (g_watcherThread) {
        WaitForSingleObject(g_watcherThread, 2000);
        CloseHandle(g_watcherThread);
        g_watcherThread = nullptr;
    }
    if (g_dirHandle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_dirHandle);
        g_dirHandle = INVALID_HANDLE_VALUE;
    }
    if (g_stopEvent) {
        CloseHandle(g_stopEvent);
        g_stopEvent = nullptr;
    }

    Log("StateSync stopped.");
}

bool StateSync::IsFollowScaleEnabled() noexcept {
    return g_followScale.load(std::memory_order_relaxed);
}

bool StateSync::IsRootMarkEnabled() noexcept {
    return g_rootMark.load(std::memory_order_relaxed);
}

bool StateSync::IsOutOfScaleAlertEnabled() noexcept {
    return g_outOfScaleAlert.load(std::memory_order_relaxed);
}

int StateSync::GetScaleDegreeMode() noexcept {
    return g_scaleDegreeMode.load(std::memory_order_relaxed);
}

int StateSync::GetScaleSource() noexcept {
    return g_scaleSource.load(std::memory_order_relaxed);
}

int StateSync::GetCustomRoot() noexcept {
    return g_customRoot.load(std::memory_order_relaxed);
}

uint16_t StateSync::GetCustomScaleMask() noexcept {
    return g_customScaleMask.load(std::memory_order_relaxed);
}

int StateSync::GetPianoRollTheme() noexcept {
    return g_pianoRollTheme.load(std::memory_order_relaxed);
}

bool StateSync::IsLockPlayheadBarOnTempoEnabled() noexcept {
    return g_lockPlayheadBarOnTempo.load(std::memory_order_relaxed);
}

int StateSync::GetAutoPinMode() noexcept {
    return g_autoPinMode.load(std::memory_order_relaxed);
}

StateSync::RenderState StateSync::GetRenderState() noexcept {
    const uint64_t v = g_packedRenderState.load(std::memory_order_relaxed);
    RenderState s;
    s.followScale = (v & (1ull << 0)) != 0;
    s.rootMark = (v & (1ull << 1)) != 0;
    s.outOfScaleAlert = (v & (1ull << 2)) != 0;
    s.scaleDegreeMode = static_cast<int>((v >> 4) & 0x3u);
    s.scaleSource = static_cast<int>((v >> 6) & 0x3u);
    s.customRoot = static_cast<int>((v >> 8) & 0xFu);
    s.pianoRollTheme = static_cast<int>((v >> 12) & 0x3u);
    s.customScaleMask = static_cast<uint16_t>((v >> 16) & 0x0FFFu);
    return s;
}

void StateSync::RequestHostRepaint() {
    EnumWindows(&EnumHostWindowProc, static_cast<LPARAM>(GetCurrentProcessId()));
}

bool StateSync::IsFileLoggingEnabled() noexcept {
    return g_loggingEnabled.load(std::memory_order_relaxed);
}

void StateSync::Log(const char* message) {
    if (!g_loggingEnabled.load(std::memory_order_relaxed) || !message || g_logFilePath.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_logMutex);
    std::ofstream out(g_logFilePath, std::ios::app);
    if (!out.is_open()) {
        return;
    }

    SYSTEMTIME st = {};
    GetLocalTime(&st);
    char prefix[64] = {};
    std::snprintf(prefix, sizeof(prefix), "[%04u-%02u-%02u %02u:%02u:%02u.%03u] ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    out << prefix << message << "\n";
}

void StateSync::LogFormat(const char* fmt, ...) {
    if (!g_loggingEnabled.load(std::memory_order_relaxed) || !fmt) {
        return;
    }
    char buffer[512] = {};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    Log(buffer);
}

bool StateSync::ReloadStateFile(bool triggerRepaintOnChange) {
    std::ifstream in(g_stateFilePath);
    if (!in.is_open()) {
        return false;
    }

    int schema = 1;
    bool nextFollow = g_followScale.load(std::memory_order_relaxed);
    bool nextRootMark = g_rootMark.load(std::memory_order_relaxed);
    bool nextOutOfScaleAlert = g_outOfScaleAlert.load(std::memory_order_relaxed);
    int nextDegreeMode = g_scaleDegreeMode.load(std::memory_order_relaxed);
    int nextScaleSource = g_scaleSource.load(std::memory_order_relaxed);
    int nextCustomRoot = g_customRoot.load(std::memory_order_relaxed);
    uint16_t nextCustomMask = g_customScaleMask.load(std::memory_order_relaxed);
    int nextTheme = g_pianoRollTheme.load(std::memory_order_relaxed);
    bool nextLockBar = g_lockPlayheadBarOnTempo.load(std::memory_order_relaxed);
    int nextAutoPin = g_autoPinMode.load(std::memory_order_relaxed);
    bool hasThemeField = false;
    bool legacyLightRoll = false;
    int64_t nextSeq = g_lastSeq.load(std::memory_order_relaxed);

    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = Trim(line.substr(0, eq));
        const std::string val = Trim(line.substr(eq + 1));
        if (key == "schema") {
            try {
                schema = std::stoi(val);
            } catch (...) {
            }
        } else if (key == "followScale") {
            nextFollow = (val != "0" && val != "false");
        } else if (key == "rootMark") {
            nextRootMark = (val != "0" && val != "false");
        } else if (key == "outOfScaleAlert") {
            nextOutOfScaleAlert = (val != "0" && val != "false");
        } else if (key == "scaleDegreeMode") {
            try {
                int parsed = std::stoi(val);
                if (parsed >= 0 && parsed <= 2) {
                    nextDegreeMode = parsed;
                }
            } catch (...) {
            }
        } else if (key == "scaleSource") {
            try {
                int parsed = std::stoi(val);
                if (parsed >= 0 && parsed <= 2) {
                    nextScaleSource = parsed;
                }
            } catch (...) {
            }
        } else if (key == "customRoot") {
            try {
                int parsed = std::stoi(val);
                if (parsed >= 0 && parsed < 12) {
                    nextCustomRoot = parsed;
                }
            } catch (...) {
            }
        } else if (key == "customScaleMask") {
            try {
                int parsed = std::stoi(val);
                if (parsed > 0 && parsed <= 0x0FFF) {
                    nextCustomMask = static_cast<uint16_t>(parsed);
                }
            } catch (...) {
            }
        } else if (key == "pianoRollTheme") {
            try {
                int parsed = std::stoi(val);
                if (parsed >= 0 && parsed <= 3) {
                    nextTheme = parsed;
                    hasThemeField = true;
                }
            } catch (...) {
            }
        } else if (key == "lightRoll") {
            legacyLightRoll = (val != "0" && val != "false");
        } else if (key == "lockPlayheadBarOnTempo") {
            nextLockBar = (val != "0" && val != "false");
        } else if (key == "autoPinMode") {
            try {
                int parsed = std::stoi(val);
                if (parsed >= 0 && parsed <= 2) {
                    nextAutoPin = parsed;
                }
            } catch (...) {
            }
        } else if (key == "seq") {
            try {
                nextSeq = std::stoll(val);
            } catch (...) {
            }
        }
    }

    if (schema < 2) {
        nextFollow = false;
        nextTheme = 0;
    } else if (!hasThemeField) {
        nextTheme = legacyLightRoll ? 1 : 0;
    }
    if (schema < 4) {
        nextOutOfScaleAlert = false;
        nextDegreeMode = 0;
        nextScaleSource = 0;
    }
    if (schema < 5) {
        nextAutoPin = 0;
    }

    const bool prevFollow = g_followScale.exchange(nextFollow, std::memory_order_relaxed);
    const bool prevRootMark = g_rootMark.exchange(nextRootMark, std::memory_order_relaxed);
    const bool prevAlert = g_outOfScaleAlert.exchange(nextOutOfScaleAlert, std::memory_order_relaxed);
    const int prevDegree = g_scaleDegreeMode.exchange(nextDegreeMode, std::memory_order_relaxed);
    const int prevSource = g_scaleSource.exchange(nextScaleSource, std::memory_order_relaxed);
    const int prevRoot = g_customRoot.exchange(nextCustomRoot, std::memory_order_relaxed);
    const uint16_t prevMask = g_customScaleMask.exchange(nextCustomMask, std::memory_order_relaxed);
    const int prevTheme = g_pianoRollTheme.exchange(nextTheme, std::memory_order_relaxed);
    const bool prevLockBar = g_lockPlayheadBarOnTempo.exchange(nextLockBar, std::memory_order_relaxed);
    const int prevAutoPin = g_autoPinMode.exchange(nextAutoPin, std::memory_order_relaxed);
    g_packedRenderState.store(
        PackRenderStateBits(
            nextFollow, nextRootMark, nextOutOfScaleAlert,
            nextDegreeMode, nextScaleSource, nextCustomRoot,
            nextTheme, nextCustomMask),
        std::memory_order_relaxed);
    const int64_t prevSeq = g_lastSeq.exchange(nextSeq, std::memory_order_relaxed);

    const bool visualChanged = (prevFollow != nextFollow) || (prevRootMark != nextRootMark) ||
                               (prevAlert != nextOutOfScaleAlert) || (prevDegree != nextDegreeMode) ||
                               (prevSource != nextScaleSource) || (prevRoot != nextCustomRoot) ||
                               (prevMask != nextCustomMask) || (prevTheme != nextTheme);
    const bool changed = visualChanged || (prevLockBar != nextLockBar) ||
                         (prevAutoPin != nextAutoPin) || (prevSeq != nextSeq);
    if (changed) {
        LogFormat("State updated: schema=%d follow=%d root=%d alert=%d deg=%d src=%d cRoot=%d cMask=0x%X theme=%d lockBar=%d autoPin=%d seq=%lld",
                  schema, nextFollow ? 1 : 0, nextRootMark ? 1 : 0, nextOutOfScaleAlert ? 1 : 0,
                  nextDegreeMode, nextScaleSource, nextCustomRoot, static_cast<unsigned>(nextCustomMask),
                  nextTheme, nextLockBar ? 1 : 0, nextAutoPin, static_cast<long long>(nextSeq));
        if (triggerRepaintOnChange && (visualChanged || prevSeq != nextSeq)) {
            RequestHostRepaint();
        }
    }
    return changed;
}

DWORD WINAPI StateSync::WatcherThreadProc(LPVOID) {
    g_dirHandle = CreateFileW(
        g_settingsDir.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);

    if (g_dirHandle == INVALID_HANDLE_VALUE) {
        Log("Failed to open settings directory for watching.");
        return 0;
    }

    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ioEvent) {
        return 0;
    }

    alignas(DWORD) uint8_t buffer[4096] = {};
    constexpr DWORD kNotifyFilter = FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE;

    while (g_running.load(std::memory_order_relaxed)) {
        ResetEvent(ioEvent);
        OVERLAPPED ov = {};
        ov.hEvent = ioEvent;

        if (!ReadDirectoryChangesW(g_dirHandle, buffer, sizeof(buffer), FALSE, kNotifyFilter, nullptr, &ov, nullptr)) {
            if (GetLastError() != ERROR_IO_PENDING) {
                break;
            }
        }

        HANDLE handles[2] = {g_stopEvent, ioEvent};
        const DWORD waitResult = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        if (waitResult == WAIT_OBJECT_0) {
            CancelIoEx(g_dirHandle, &ov);
            break;
        }
        if (waitResult != WAIT_OBJECT_0 + 1) {
            break;
        }

        DWORD bytesReturned = 0;
        if (!GetOverlappedResult(g_dirHandle, &ov, &bytesReturned, FALSE) || bytesReturned == 0) {
            continue;
        }

        bool stateTouched = false;
        const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer);
        while (true) {
            std::wstring name(info->FileName, info->FileNameLength / sizeof(wchar_t));
            if (_wcsicmp(name.c_str(), kStateFileName) == 0) {
                stateTouched = true;
                break;
            }
            if (info->NextEntryOffset == 0) {
                break;
            }
            info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(
                reinterpret_cast<const uint8_t*>(info) + info->NextEntryOffset);
        }

        if (stateTouched) {
            // 等待写入句柄关闭后读取最新状态
            Sleep(15);
            ReloadStateFile(true);
        }
    }

    CloseHandle(ioEvent);
    return 0;
}

} // namespace fsa
