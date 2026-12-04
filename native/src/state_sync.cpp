#include "state_sync.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <objbase.h>
#include <shlobj.h>
#include <sstream>
#include <string>

namespace fsa {

namespace {

constexpr wchar_t kStateFileName[] = L"FenderScaleAssistant.state";
constexpr wchar_t kLogFileName[] = L"FenderScaleAssistant.log";

constexpr int kCurrentStateSchema = 2;

std::atomic<bool> g_followScale{false};
std::atomic<bool> g_rootMark{true};
std::atomic<bool> g_lightRoll{false};
std::atomic<int64_t> g_lastSeq{-1};
std::atomic<bool> g_running{false};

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

    g_settingsDir = ResolveSettingsDir(selfModule);
    g_stateFilePath = g_settingsDir + L"\\" + kStateFileName;
    g_logFilePath = g_settingsDir + L"\\" + kLogFileName;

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

bool StateSync::IsLightRollEnabled() noexcept {
    return g_lightRoll.load(std::memory_order_relaxed);
}

void StateSync::RequestHostRepaint() {
    EnumWindows(&EnumHostWindowProc, static_cast<LPARAM>(GetCurrentProcessId()));
}

void StateSync::Log(const char* message) {
    if (!message || g_logFilePath.empty()) {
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
    if (!fmt) {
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
    bool nextLightRoll = g_lightRoll.load(std::memory_order_relaxed);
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
        } else if (key == "lightRoll") {
            nextLightRoll = (val != "0" && val != "false");
        } else if (key == "seq") {
            try {
                nextSeq = std::stoll(val);
            } catch (...) {
            }
        }
    }

    // 兼容旧版状态文件（无 schema=2）：启动时保持默认关闭，等待扩展写入新 schema 状态
    if (schema < kCurrentStateSchema) {
        nextFollow = false;
        nextLightRoll = false;
    }

    const bool prevFollow = g_followScale.exchange(nextFollow, std::memory_order_relaxed);
    const bool prevRootMark = g_rootMark.exchange(nextRootMark, std::memory_order_relaxed);
    const bool prevLightRoll = g_lightRoll.exchange(nextLightRoll, std::memory_order_relaxed);
    const int64_t prevSeq = g_lastSeq.exchange(nextSeq, std::memory_order_relaxed);

    const bool changed = (prevFollow != nextFollow) || (prevRootMark != nextRootMark) ||
                         (prevLightRoll != nextLightRoll) || (prevSeq != nextSeq);
    if (changed) {
        LogFormat("State updated: schema=%d followScale=%d rootMark=%d lightRoll=%d seq=%lld",
                  schema, nextFollow ? 1 : 0, nextRootMark ? 1 : 0, nextLightRoll ? 1 : 0,
                  static_cast<long long>(nextSeq));
        if (triggerRepaintOnChange) {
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
