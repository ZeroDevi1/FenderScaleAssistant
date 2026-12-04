#include "somf/host_bridge.h"

#include "somf/diagnostics.h"

#include <cstring>
#include <cwchar>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace somf {

namespace {

constexpr UINT kMsgRunUiTask = WM_APP + 0x41;
constexpr UINT kMsgShutdownDispatcher = WM_APP + 0x42;

struct PendingUiTask {
    HostBridge::UiTaskFn fn = nullptr;
    void* userData = nullptr;
};

std::mutex g_dispatchMutex;
HWND g_dispatchHwnd = nullptr;
DWORD g_dispatchThreadId = 0;
UINT_PTR g_nextTimerId = 0x6100;
std::unordered_map<UINT_PTR, PendingUiTask> g_timerTasks;
std::atomic<bool> g_dispatcherClosing{false};

BOOL CALLBACK EnumHostWindowProc(HWND hwnd, LPARAM lParam) {
    const DWORD targetPid = static_cast<DWORD>(lParam);
    DWORD windowPid = 0;
    GetWindowThreadProcessId(hwnd, &windowPid);
    if (windowPid == targetPid && IsWindowVisible(hwnd)) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    return TRUE;
}

LRESULT CALLBACK UiDispatchWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kMsgRunUiTask) {
        auto* task = reinterpret_cast<PendingUiTask*>(lParam);
        if (task) {
            if (!g_dispatcherClosing.load(std::memory_order_acquire) && task->fn) {
                task->fn(task->userData);
            }
            delete task;
        }
        return 0;
    }
    if (msg == WM_TIMER) {
        const UINT_PTR timerId = static_cast<UINT_PTR>(wParam);
        KillTimer(hwnd, timerId);
        PendingUiTask task{};
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(g_dispatchMutex);
            auto it = g_timerTasks.find(timerId);
            if (it != g_timerTasks.end()) {
                task = it->second;
                g_timerTasks.erase(it);
                found = true;
            }
        }
        if (found && !g_dispatcherClosing.load(std::memory_order_acquire) && task.fn) {
            task.fn(task.userData);
        }
        return 0;
    }
    if (msg == kMsgShutdownDispatcher) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        std::lock_guard<std::mutex> lock(g_dispatchMutex);
        g_timerTasks.clear();
        if (g_dispatchHwnd == hwnd) {
            g_dispatchHwnd = nullptr;
            g_dispatchThreadId = 0;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool VtableTypeCache::Matches(const void* obj, const char* expectedClassName) noexcept {
    if (!obj || !expectedClassName) {
        return false;
    }
    const auto vt = *reinterpret_cast<const uintptr_t*>(obj);
    if (vt == 0) {
        return false;
    }
    if (vt == positive_.load(std::memory_order_acquire)) {
        return true;
    }
    for (size_t i = 0; i < kNegativeSlots; ++i) {
        if (vt == negatives_[i].load(std::memory_order_acquire)) {
            return false;
        }
    }
    const char* name = HostBridge::GetCclClassName(obj);
    if (!name) {
        return false;
    }
    if (std::strcmp(name, expectedClassName) == 0) {
        positive_.store(vt, std::memory_order_release);
        return true;
    }
    const uint32_t slot = nextNegSlot_.fetch_add(1, std::memory_order_relaxed) % kNegativeSlots;
    negatives_[slot].store(vt, std::memory_order_release);
    return false;
}

HostBinaryInfo HostBridge::QueryHostBinaryInfo(HMODULE hostModule, const wchar_t* baselineVersion) {
    HostBinaryInfo info{};
    if (!hostModule) {
        return info;
    }
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(hostModule, exePath, MAX_PATH) == 0) {
        return info;
    }
    const wchar_t* exeName = std::wcsrchr(exePath, L'\\');
    exeName = exeName ? (exeName + 1) : exePath;

    char utf8Name[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, exeName, -1, utf8Name, static_cast<int>(sizeof(utf8Name)), nullptr, nullptr);
    info.exeName = utf8Name;

    DWORD handle = 0;
    const DWORD infoSize = GetFileVersionInfoSizeW(exePath, &handle);
    if (infoSize == 0) {
        return info;
    }

    std::vector<uint8_t> infoBuf(infoSize);
    if (!GetFileVersionInfoW(exePath, 0, infoSize, infoBuf.data())) {
        return info;
    }

    struct LangAndCodePage {
        WORD language;
        WORD codePage;
    };
    LangAndCodePage* translate = nullptr;
    UINT translateBytes = 0;
    WORD lang = 0x0409;
    WORD codePage = 0x04B0;
    if (VerQueryValueW(infoBuf.data(), L"\\VarFileInfo\\Translation",
                       reinterpret_cast<void**>(&translate), &translateBytes) &&
        translate && translateBytes >= sizeof(LangAndCodePage)) {
        lang = translate[0].language;
        codePage = translate[0].codePage;
    }

    wchar_t subBlock[64] = {};
    swprintf_s(subBlock, L"\\StringFileInfo\\%04x%04x\\FileVersion", lang, codePage);
    wchar_t* fileVersion = nullptr;
    UINT fileVersionLen = 0;
    if (VerQueryValueW(infoBuf.data(), subBlock, reinterpret_cast<void**>(&fileVersion), &fileVersionLen) &&
        fileVersion) {
        char utf8Ver[64] = {};
        WideCharToMultiByte(CP_UTF8, 0, fileVersion, -1, utf8Ver, static_cast<int>(sizeof(utf8Ver)), nullptr, nullptr);
        info.fileVersion = utf8Ver;
        if (baselineVersion) {
            info.isBaseline = (wcscmp(fileVersion, baselineVersion) == 0);
        }
    }
    return info;
}

void HostBridge::RequestHostRepaint() noexcept {
    EnumWindows(EnumHostWindowProc, static_cast<LPARAM>(GetCurrentProcessId()));
}

const char* HostBridge::GetCclClassName(const void* obj) noexcept {
    if (!obj) {
        return nullptr;
    }
    const auto* vtable = *reinterpret_cast<void* const* const*>(obj);
    if (!vtable) {
        return nullptr;
    }
    using GetClassInfoFn = const void* (*)(const void*);
    auto fn = reinterpret_cast<GetClassInfoFn>(vtable[kObjectGetClassInfoVtableOffset / sizeof(void*)]);
    if (!fn) {
        return nullptr;
    }
    const auto* cls = static_cast<const uint8_t*>(fn(obj));
    if (!cls) {
        return nullptr;
    }
    const char* name = nullptr;
    std::memcpy(&name, cls + kClassInfoNameOffset, sizeof(name));
    return name;
}

bool HostBridge::InheritsCclClass(const void* obj, const char* targetClassName) noexcept {
    if (!obj || !targetClassName) {
        return false;
    }
    const auto* vtable = *reinterpret_cast<void* const* const*>(obj);
    if (!vtable) {
        return false;
    }
    using GetClassInfoFn = const void* (*)(const void*);
    auto fn = reinterpret_cast<GetClassInfoFn>(vtable[kObjectGetClassInfoVtableOffset / sizeof(void*)]);
    if (!fn) {
        return false;
    }
    const auto* cls = static_cast<const uint8_t*>(fn(obj));
    for (int depth = 0; cls && depth < 16; ++depth) {
        const char* name = nullptr;
        std::memcpy(&name, cls + kClassInfoNameOffset, sizeof(name));
        if (name && std::strcmp(name, targetClassName) == 0) {
            return true;
        }
        const uint8_t* parent = nullptr;
        std::memcpy(&parent, cls + kClassInfoParentOffset, sizeof(parent));
        cls = parent;
    }
    return false;
}

bool HostBridge::EnsureUiDispatcherOnCurrentThread() noexcept {
    std::lock_guard<std::mutex> lock(g_dispatchMutex);
    if (g_dispatchHwnd && IsWindow(g_dispatchHwnd)) {
        return true;
    }
    g_dispatcherClosing.store(false, std::memory_order_release);

    static bool s_classRegistered = false;
    constexpr wchar_t kClassName[] = L"SomfUiDispatchWindow";
    if (!s_classRegistered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = UiDispatchWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        if (RegisterClassW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            s_classRegistered = true;
        } else {
            return false;
        }
    }

    HWND hwnd = CreateWindowExW(
        0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        return false;
    }
    g_dispatchHwnd = hwnd;
    g_dispatchThreadId = GetCurrentThreadId();
    return true;
}

bool HostBridge::PostUiTask(UiTaskFn fn, void* userData, uint32_t delayMs) noexcept {
    if (!fn || g_dispatcherClosing.load(std::memory_order_acquire)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(g_dispatchMutex);
    if (!g_dispatchHwnd || !IsWindow(g_dispatchHwnd)) {
        return false;
    }

    if (delayMs == 0) {
        auto* task = new (std::nothrow) PendingUiTask{fn, userData};
        if (!task) {
            return false;
        }
        if (!PostMessageW(g_dispatchHwnd, kMsgRunUiTask, 0, reinterpret_cast<LPARAM>(task))) {
            delete task;
            return false;
        }
        return true;
    }

    const UINT_PTR timerId = g_nextTimerId++;
    g_timerTasks[timerId] = PendingUiTask{fn, userData};
    if (SetTimer(g_dispatchHwnd, timerId, delayMs, nullptr) == 0) {
        g_timerTasks.erase(timerId);
        return false;
    }
    return true;
}

void HostBridge::ShutdownUiDispatcher(bool isProcessTerminating) noexcept {
    g_dispatcherClosing.store(true, std::memory_order_release);
    HWND hwnd = nullptr;
    DWORD ownerTid = 0;
    {
        std::lock_guard<std::mutex> lock(g_dispatchMutex);
        hwnd = g_dispatchHwnd;
        ownerTid = g_dispatchThreadId;
        g_timerTasks.clear();
    }

    if (!hwnd || !IsWindow(hwnd) || isProcessTerminating) {
        std::lock_guard<std::mutex> lock(g_dispatchMutex);
        g_dispatchHwnd = nullptr;
        g_dispatchThreadId = 0;
        return;
    }

    // 严格遵守 Win32 规范：仅在创建线程直接 DestroyWindow，跨线程通过消息投递让创建线程销毁
    if (GetCurrentThreadId() == ownerTid) {
        DestroyWindow(hwnd);
    } else {
        PostMessageW(hwnd, kMsgShutdownDispatcher, 0, 0);
    }
}

} // namespace somf
