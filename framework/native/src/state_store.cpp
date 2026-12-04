#include "somf/state_store.h"

#include "somf/diagnostics.h"
#include "somf/host_bridge.h"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <objbase.h>
#include <shlobj.h>
#include <sstream>
#include <vector>

namespace somf {

namespace {

constexpr wchar_t kStateFileName[] = L"StudioOneModFramework.state";
constexpr wchar_t kLegacyStateFileName[] = L"FenderScaleAssistant.state";

std::mutex g_stateMutex;
std::unordered_map<std::string, std::string> g_kv;
std::vector<StateStore::Listener> g_listeners;
int64_t g_lastSeq = -1;

std::wstring g_extensionDir;
std::wstring g_settingsDir;
std::wstring g_stateFilePath;
std::wstring g_legacyStateFilePath;

std::atomic<bool> g_running{false};
HANDLE g_stopEvent = nullptr;
HANDLE g_dirHandle = INVALID_HANDLE_VALUE;
HANDLE g_watcherThread = nullptr;

std::string Trim(const std::string& s) {
    size_t start = 0;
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

bool FileExistsW(const std::wstring& path) noexcept {
    if (path.empty()) {
        return false;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool ParseBoolStr(const std::string& v, bool fallback) noexcept {
    if (v == "1" || v == "true" || v == "TRUE" || v == "on") return true;
    if (v == "0" || v == "false" || v == "FALSE" || v == "off") return false;
    return fallback;
}

} // namespace

bool StateSnapshot::Has(const std::string& key) const noexcept {
    return kv_.find(key) != kv_.end();
}

bool StateSnapshot::GetBool(const std::string& key, bool fallback) const noexcept {
    auto it = kv_.find(key);
    return (it == kv_.end()) ? fallback : ParseBoolStr(it->second, fallback);
}

int StateSnapshot::GetInt(const std::string& key, int minVal, int maxVal, int fallback) const noexcept {
    auto it = kv_.find(key);
    if (it == kv_.end() || it->second.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const long v = std::strtol(it->second.c_str(), &end, 10);
    if (end == it->second.c_str() || v < minVal || v > maxVal) {
        return fallback;
    }
    return static_cast<int>(v);
}

uint32_t StateSnapshot::GetHexU32(const std::string& key, uint32_t fallback) const noexcept {
    auto it = kv_.find(key);
    if (it == kv_.end() || it->second.empty()) {
        return fallback;
    }
    char* end = nullptr;
    const unsigned long v = std::strtoul(it->second.c_str(), &end, 16);
    if (end == it->second.c_str()) {
        return fallback;
    }
    return static_cast<uint32_t>(v);
}

std::string StateSnapshot::GetString(const std::string& key, const std::string& fallback) const {
    auto it = kv_.find(key);
    return (it == kv_.end()) ? fallback : it->second;
}

std::wstring StateStore::ResolveExtensionDir(HMODULE selfModule) {
    wchar_t modulePath[MAX_PATH] = {};
    if (selfModule && GetModuleFileNameW(selfModule, modulePath, MAX_PATH) > 0) {
        std::wstring dir(modulePath);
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

std::wstring StateStore::ResolveSettingsDir(HMODULE selfModule) {
    wchar_t modulePath[MAX_PATH] = {};
    if (selfModule && GetModuleFileNameW(selfModule, modulePath, MAX_PATH) > 0) {
        std::wstring path(modulePath);
        // <AppSettings>\Extensions\<extId>\plugins\win_x64\StudioOneModFramework.dll -> 上溯 5 级定位宿主实际 AppSettings 目录
        std::wstring dir = path;
        bool ok = true;
        for (int i = 0; i < 5; ++i) {
            const size_t slash = dir.find_last_of(L"\\/");
            if (slash == std::wstring::npos) {
                ok = false;
                break;
            }
            dir.resize(slash);
        }
        if (ok && !dir.empty()) {
            const DWORD attrs = GetFileAttributesW(dir.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                return dir;
            }
        }
    }

    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPath)) && appDataPath) {
        std::wstring dir = std::wstring(appDataPath) + L"\\Fender\\Studio Pro 8";
        CoTaskMemFree(appDataPath);
        return dir;
    }
    return {};
}

bool StateStore::Start(HMODULE selfModule) {
    if (g_running.exchange(true, std::memory_order_acq_rel)) {
        return true;
    }

    g_extensionDir = ResolveExtensionDir(selfModule);
    g_settingsDir = ResolveSettingsDir(selfModule);
    Diagnostics::Initialize(g_extensionDir, g_settingsDir);

    if (!g_settingsDir.empty()) {
        g_stateFilePath = g_settingsDir + L"\\" + kStateFileName;
        g_legacyStateFilePath = g_settingsDir + L"\\" + kLegacyStateFileName;

        // 首次升级迁移：若新状态文件不存在且旧 FenderScaleAssistant.state 存在，自动迁移配置
        if (!FileExistsW(g_stateFilePath) && FileExistsW(g_legacyStateFilePath)) {
            if (CopyFileW(g_legacyStateFilePath.c_str(), g_stateFilePath.c_str(), TRUE)) {
                Diagnostics::Log("Migrated legacy FenderScaleAssistant.state -> StudioOneModFramework.state.");
            }
        }
    }

    ReloadStateFile(false);

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_settingsDir.empty() && g_stopEvent) {
        g_watcherThread = CreateThread(nullptr, 0, WatcherThreadProc, nullptr, 0, nullptr);
    }
    return true;
}

void StateStore::Stop(bool isProcessTerminating) {
    if (!g_running.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    if (isProcessTerminating) {
        // 进程终止期跳过跨线程等待与句柄关闭，避免在 Loader Lock 下死锁或触发 STATUS_INVALID_HANDLE
        if (g_stopEvent) {
            SetEvent(g_stopEvent);
        }
        return;
    }
    if (g_stopEvent) {
        SetEvent(g_stopEvent);
    }
    if (g_dirHandle != INVALID_HANDLE_VALUE) {
        CancelIoEx(g_dirHandle, nullptr);
    }
    if (g_watcherThread) {
        WaitForSingleObject(g_watcherThread, 1500);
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
    std::lock_guard<std::mutex> lock(g_stateMutex);
    g_listeners.clear();
}

std::wstring StateStore::GetExtensionDir() {
    return g_extensionDir;
}

std::wstring StateStore::GetSettingsDir() {
    return g_settingsDir;
}

void StateStore::Subscribe(Listener listener) {
    if (!listener) {
        return;
    }
    std::unordered_map<std::string, std::string> copy;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        g_listeners.push_back(listener);
        copy = g_kv;
    }
    StateSnapshot snap(copy);
    listener(snap, false);
}

void StateStore::DispatchCurrentSnapshotTo(const Listener& listener) {
    if (!listener) {
        return;
    }
    std::unordered_map<std::string, std::string> copy;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        copy = g_kv;
    }
    StateSnapshot snap(copy);
    listener(snap, false);
}

bool StateStore::GetBool(const std::string& key, bool fallback) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return StateSnapshot(g_kv).GetBool(key, fallback);
}

int StateStore::GetInt(const std::string& key, int minVal, int maxVal, int fallback) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return StateSnapshot(g_kv).GetInt(key, minVal, maxVal, fallback);
}

uint32_t StateStore::GetHexU32(const std::string& key, uint32_t fallback) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return StateSnapshot(g_kv).GetHexU32(key, fallback);
}

std::string StateStore::GetString(const std::string& key, const std::string& fallback) {
    std::lock_guard<std::mutex> lock(g_stateMutex);
    return StateSnapshot(g_kv).GetString(key, fallback);
}

bool StateStore::ReloadStateFile(bool triggerRepaintOnChange) {
    if (g_stateFilePath.empty()) {
        return false;
    }

    std::ifstream in(g_stateFilePath, std::ios::binary);
    if (!in) {
        return false;
    }

    std::unordered_map<std::string, std::string> parsed;
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == '#') {
            continue;
        }
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = Trim(trimmed.substr(0, eq));
        std::string val = Trim(trimmed.substr(eq + 1));
        if (!key.empty()) {
            parsed[std::move(key)] = std::move(val);
        }
    }

    int64_t newSeq = -1;
    auto seqIt = parsed.find("seq");
    if (seqIt != parsed.end() && !seqIt->second.empty()) {
        newSeq = std::strtoll(seqIt->second.c_str(), nullptr, 10);
    }

    bool changed = false;
    std::vector<Listener> listenersCopy;
    {
        std::lock_guard<std::mutex> lock(g_stateMutex);
        if (parsed != g_kv || (newSeq >= 0 && newSeq != g_lastSeq)) {
            changed = true;
            g_kv = parsed;
            if (newSeq >= 0) {
                g_lastSeq = newSeq;
            }
            listenersCopy = g_listeners;
        }
    }

    if (changed) {
        StateSnapshot snap(parsed);
        for (const auto& cb : listenersCopy) {
            if (cb) {
                cb(snap, true);
            }
        }
        if (triggerRepaintOnChange) {
            HostBridge::RequestHostRepaint();
        }
    }
    return true;
}

DWORD WINAPI StateStore::WatcherThreadProc(LPVOID /*param*/) {
    g_dirHandle = CreateFileW(
        g_settingsDir.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);

    if (g_dirHandle == INVALID_HANDLE_VALUE) {
        while (g_running.load(std::memory_order_acquire)) {
            if (WaitForSingleObject(g_stopEvent, 250) == WAIT_OBJECT_0) {
                break;
            }
            ReloadStateFile(true);
        }
        return 0;
    }

    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ioEvent) {
        return 0;
    }

    alignas(DWORD) uint8_t buffer[4096] = {};
    while (g_running.load(std::memory_order_acquire)) {
        ResetEvent(ioEvent);
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;

        const BOOL ok = ReadDirectoryChangesW(
            g_dirHandle,
            buffer,
            sizeof(buffer),
            FALSE,
            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE,
            nullptr,
            &ov,
            nullptr);

        if (!ok) {
            if (WaitForSingleObject(g_stopEvent, 200) == WAIT_OBJECT_0) {
                break;
            }
            continue;
        }

        HANDLE handles[2] = { g_stopEvent, ioEvent };
        const DWORD waitRes = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
        if (waitRes == WAIT_OBJECT_0) {
            CancelIoEx(g_dirHandle, &ov);
            break;
        }
        if (waitRes != WAIT_OBJECT_0 + 1) {
            break;
        }

        DWORD bytesTransferred = 0;
        if (!GetOverlappedResult(g_dirHandle, &ov, &bytesTransferred, FALSE) || bytesTransferred == 0) {
            continue;
        }

        bool stateTouched = false;
        const auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer);
        for (;;) {
            std::wstring changedName(info->FileName, info->FileNameLength / sizeof(wchar_t));
            if (_wcsicmp(changedName.c_str(), kStateFileName) == 0) {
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
            Sleep(15); // 等待宿主写入并关闭句柄
            ReloadStateFile(true);
        }
    }

    CloseHandle(ioEvent);
    return 0;
}

} // namespace somf
