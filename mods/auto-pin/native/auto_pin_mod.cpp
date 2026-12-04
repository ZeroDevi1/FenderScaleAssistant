#include "somf/mod_api.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

namespace somf::mods::auto_pin {

namespace {

constexpr BytePattern kPatPlugInEditorCreateView = {
    "autoPin.plugInEditorCreateView", 0x0CD00C0,
    "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9 48 81 EC C0 00 00 00 "
    "4D 8B E9 4D 8B E0 48 8B FA 4C 8B F9 45 33 F6 41 8B DE 89 5D 97 "
    "48 8D B1 78 FF FF FF 44 38 B6 C9 01 00 00"
};

constexpr BytePattern kPatDeviceMgrRestore = {
    "autoPin.deviceMgrRestore", 0x091C7C0,
    "48 89 54 24 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 28 FF FF FF 48 81 EC D8 01 00 00 "
    "4C 8B FA 4C 8B F1 33 DB 44 8B E3 89 5C 24 20 48 8D B9 18 02 00 00 48 89 7D 68 44 0F B6 2F"
};

constexpr BytePattern kPatDeviceMgrFollow = {
    "autoPin.deviceMgrFollow", 0x091E8A0,
    "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9 48 81 EC F0 00 00 00 "
    "48 8B DA 4C 8B F9 45 33 F6 F6 42 38 01 0F 85 ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B F0 48 85 C0 74 0C 4C 39 B0 98"
};

constexpr BytePattern kPatCclGuiSetPinned = {
    "autoPin.cclgui.setPinned", 0x25FA10,
    "40 53 48 83 EC 30 0F B6 DA 48 8B 01 FF 90 F0 00 00 00 48 85 C0 74 ?? "
    "48 8D 48 30 48 8B 01 4C 8B 88 B8 00 00 00 B8 01 00 00 00 66 89 44 24 20 48 89 5C 24 28"
};

constexpr BytePattern kPatCclGuiFindDetachedFrame = {
    "autoPin.cclgui.findDetachedFrame", 0x265FD0,
    "48 89 5C 24 08 57 48 83 EC 20 48 85 C9 0F 84 ?? ?? ?? ?? "
    "48 8B 99 B0 00 00 00 33 FF 48 85 DB 48 8D 4B D0 48 0F 44 CF "
    "48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 48 8D 15 ?? ?? ?? ?? FF 50 30"
};

constexpr BytePattern kPatCclGuiGetActiveWindow = {
    "autoPin.cclgui.getActiveWindow", 0x3BEC90,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 FF 48 8D 71 48 "
    "66 0F 1F 44 00 00 48 8B 1E 48 85 DB 74 ?? 0F 1F 84 00 00 00 00 00 "
    "48 8B 2B 48 8B 5B 08 48 8D 8D 60 01 00 00"
};

// ABI 偏移契约探针：验证/提取 createEditorView 的 this 调整量 (-0x88) 与 Device* 偏移 (+0x138 -> +0x1C0)
constexpr AbiOffsetProbe kProbeEditorThisAdjust = {
    "plugInEditor.thisAdjust(-0x88)",
    "48 8D B1 ?? ?? ?? ?? 44 38 B6",
    0x60, 3, 4, true, -0x88, true, 0, 0
};

constexpr AbiOffsetProbe kProbeEditorDeviceRelOff = {
    "plugInEditor.deviceRelOffset(+0x138)",
    "49 8B 8F ?? ?? ?? ?? 48 81 C1",
    0x100, 3, 4, false, 0x138, false, 0x80, 0x400
};

constexpr size_t kPopupFrameFlagsOffset = 0x14C;
constexpr uint8_t kPopupFramePinnableBit = 0x10;
constexpr size_t kPopupFrameIsPinnedVtableOffset = 0xE8;

using PlugInEditorCreateViewFn = void* (*)(void*, void*, void*, void*);
using DeviceEditorManagerRestoreFn = bool (*)(void*, void*);
using DeviceEditorManagerFollowFn = void (*)(void*, void*);
using CclGuiSetPinnedFn = void (*)(void*, bool);
using CclGuiFindDetachedFrameFn = void* (*)(void*);
using CclGuiGetActiveWindowFn = void* (*)(void*);

HookHandle g_createViewHook;
HookHandle g_restoreHook;
HookHandle g_followHook;

CclGuiSetPinnedFn g_setPinnedFn = nullptr;
CclGuiFindDetachedFrameFn g_findDetachedFrameFn = nullptr;
CclGuiGetActiveWindowFn g_getActiveWindowFn = nullptr;
void* g_windowManager = nullptr;

std::atomic<int> g_autoPinMode{0};
std::atomic<bool> g_available{false};
std::atomic<size_t> g_deviceOffsetFromThisPlus88{0x138};
std::atomic<int> g_logBudget{8};
std::atomic<int> g_resultLogBudget{16};

thread_local bool g_inRestoreDeviceEditors = false;
thread_local bool g_inFollowTrackSwitch = false;
thread_local bool g_inAutoPinExec = false;

struct ScopedThreadFlag {
    bool& flag;
    bool prev;
    explicit ScopedThreadFlag(bool& f) noexcept : flag(f), prev(f) { flag = true; }
    ~ScopedThreadFlag() noexcept { flag = prev; }
};

template <typename Fn>
Fn GetVtableMethod(void* obj, size_t offset) noexcept {
    auto* vtable = *reinterpret_cast<uint8_t* const*>(obj);
    return *reinterpret_cast<Fn const*>(vtable + offset);
}

bool ContainsAsciiIgnoreCase(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || !*needle) return false;
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            const char a = (p[i] >= 'A' && p[i] <= 'Z') ? static_cast<char>(p[i] + 32) : p[i];
            const char b = (needle[i] >= 'A' && needle[i] <= 'Z') ? static_cast<char>(needle[i] + 32) : needle[i];
            if (a != b) break;
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

enum class PluginEditorKind : uint8_t {
    kUnknown = 0,
    kInstrument,
    kEffect,
};

PluginEditorKind ClassifyPluginEditor(void* editor, std::string* outNames = nullptr) noexcept {
    if (!editor) return PluginEditorKind::kUnknown;
    using GetClassInfoFn = const uint8_t* (*)(void*);
    const uint8_t* ci = GetVtableMethod<GetClassInfoFn>(editor, HostBridge::kObjectGetClassInfoVtableOffset)(editor);
    PluginEditorKind found = PluginEditorKind::kUnknown;
    for (int depth = 0; ci && depth < 12; ++depth) {
        const auto* name = *reinterpret_cast<const char* const*>(ci + HostBridge::kClassInfoNameOffset);
        if (name) {
            if (outNames) {
                if (!outNames->empty()) *outNames += " -> ";
                *outNames += name;
            }
            if (found == PluginEditorKind::kUnknown) {
                if (ContainsAsciiIgnoreCase(name, "musicdevice") ||
                    ContainsAsciiIgnoreCase(name, "instrument") ||
                    ContainsAsciiIgnoreCase(name, "synth")) {
                    found = PluginEditorKind::kInstrument;
                } else if (ContainsAsciiIgnoreCase(name, "audiofx") ||
                           ContainsAsciiIgnoreCase(name, "musicfx") ||
                           ContainsAsciiIgnoreCase(name, "effect") ||
                           ContainsAsciiIgnoreCase(name, "plugin") ||
                           ContainsAsciiIgnoreCase(name, "deviceeditor")) {
                    found = PluginEditorKind::kEffect;
                }
            }
        }
        ci = *reinterpret_cast<const uint8_t* const*>(ci + HostBridge::kClassInfoParentOffset);
    }
    return found;
}

bool TryPinPopupFrame(void* popupFrame, const char** outReason = nullptr) noexcept {
    if (!popupFrame || !g_setPinnedFn) {
        if (outReason) *outReason = "null-arg";
        return false;
    }
    if (!HostBridge::InheritsCclClass(popupFrame, "PopupFrameItem")) {
        if (outReason) *outReason = "not-popup-frame";
        return false;
    }
    const uint8_t flags = *(static_cast<const uint8_t*>(popupFrame) + kPopupFrameFlagsOffset);
    if ((flags & kPopupFramePinnableBit) == 0) {
        if (outReason) *outReason = "not-pinnable";
        return false;
    }
    using IsPinnedFn = bool (*)(void*);
    if (GetVtableMethod<IsPinnedFn>(popupFrame, kPopupFrameIsPinnedVtableOffset)(popupFrame)) {
        if (outReason) *outReason = "already-pinned";
        return true;
    }
    ScopedThreadFlag guard(g_inAutoPinExec);
    g_setPinnedFn(popupFrame, true);
    if (outReason) *outReason = "pinned";
    return true;
}

bool TryAutoPinActiveWindow() noexcept {
    if (!g_available.load(std::memory_order_acquire) || g_inAutoPinExec ||
        !g_getActiveWindowFn || !g_findDetachedFrameFn || !g_windowManager) {
        return false;
    }
    void* activeWin = g_getActiveWindowFn(g_windowManager);
    if (!activeWin) {
        if (Diagnostics::IsFileLoggingEnabled() && g_resultLogBudget.load(std::memory_order_relaxed) > 0) {
            g_resultLogBudget.fetch_sub(1, std::memory_order_relaxed);
            Diagnostics::Log("AutoPin check: activeWin=null.");
        }
        return false;
    }
    void* popupFrame = g_findDetachedFrameFn(activeWin);
    if (!popupFrame) {
        if (Diagnostics::IsFileLoggingEnabled() && g_resultLogBudget.load(std::memory_order_relaxed) > 0) {
            g_resultLogBudget.fetch_sub(1, std::memory_order_relaxed);
            Diagnostics::Log("AutoPin check: detached popupFrame=null.");
        }
        return false;
    }
    const char* reason = "unknown";
    const bool ok = TryPinPopupFrame(popupFrame, &reason);
    if (Diagnostics::IsFileLoggingEnabled() && g_resultLogBudget.load(std::memory_order_relaxed) > 0) {
        g_resultLogBudget.fetch_sub(1, std::memory_order_relaxed);
        Diagnostics::LogFormat("AutoPin check: result=%s (%s).", ok ? "ok" : "skip", reason);
    }
    return ok;
}

void UiAutoPinRetryTask(void* /*userData*/) {
    if (g_autoPinMode.load(std::memory_order_relaxed) > 0 &&
        !g_inRestoreDeviceEditors && !g_inFollowTrackSwitch) {
        TryAutoPinActiveWindow();
    }
}

void UiAutoPinFirstTask(void* /*userData*/) {
    if (g_autoPinMode.load(std::memory_order_relaxed) > 0 &&
        !g_inRestoreDeviceEditors && !g_inFollowTrackSwitch) {
        if (!TryAutoPinActiveWindow()) {
            // 重型第三方 VST3 窗口可能晚于 createEditorView 激活，追加一次补检
            HostBridge::PostUiTask(&UiAutoPinRetryTask, nullptr, 180);
        }
    }
}

bool DetourDeviceEditorManagerRestore(void* manager, void* archive) {
    ScopedHookCall guard(g_restoreHook);
    auto origFn = g_restoreHook.Next<DeviceEditorManagerRestoreFn>();
    if (!origFn) return false;
    if (!guard.ShouldRun()) return origFn(manager, archive);
    ScopedThreadFlag flagGuard(g_inRestoreDeviceEditors);
    return origFn(manager, archive);
}

void DetourDeviceEditorManagerFollow(void* manager, void* trackOrMsg) {
    ScopedHookCall guard(g_followHook);
    auto origFn = g_followHook.Next<DeviceEditorManagerFollowFn>();
    if (!origFn) return;
    if (!guard.ShouldRun()) {
        origFn(manager, trackOrMsg);
        return;
    }
    ScopedThreadFlag flagGuard(g_inFollowTrackSwitch);
    origFn(manager, trackOrMsg);
}

void* DetourPlugInEditorCreateView(void* thisPlus88, void* arg2, void* arg3, void* arg4) {
    ScopedHookCall guard(g_createViewHook);
    auto origFn = g_createViewHook.Next<PlugInEditorCreateViewFn>();
    if (!origFn) return nullptr;

    void* view = origFn(thisPlus88, arg2, arg3, arg4);
    if (!guard.ShouldRun()) return view;

    const int autoPinMode = g_autoPinMode.load(std::memory_order_relaxed);
    if (autoPinMode <= 0 || !g_available.load(std::memory_order_acquire) || !thisPlus88 ||
        g_inRestoreDeviceEditors || g_inFollowTrackSwitch || g_inAutoPinExec) {
        return view;
    }

    const size_t relOff = g_deviceOffsetFromThisPlus88.load(std::memory_order_acquire);
    void* device = *reinterpret_cast<void**>(static_cast<uint8_t*>(thisPlus88) + relOff);

    const bool wantLog = Diagnostics::IsFileLoggingEnabled() && (g_logBudget.load(std::memory_order_relaxed) > 0);
    bool shouldPin = (autoPinMode == 2);
    if (!shouldPin || wantLog) {
        std::string classChain;
        const PluginEditorKind kind = ClassifyPluginEditor(device, wantLog ? &classChain : nullptr);
        if (wantLog && g_logBudget.fetch_sub(1, std::memory_order_relaxed) > 0) {
            Diagnostics::LogFormat("AutoPin createEditorView mode=%d kind=%d classes=[%s]",
                                   autoPinMode, static_cast<int>(kind), classChain.c_str());
        }
        if (autoPinMode == 1 && kind == PluginEditorKind::kInstrument) {
            shouldPin = true;
        }
    }
    if (shouldPin) {
        // 惰性在 UI 线程初始化框架统一派发窗口，确保创建与销毁线程一致性
        if (HostBridge::EnsureUiDispatcherOnCurrentThread()) {
            HostBridge::PostUiTask(&UiAutoPinFirstTask, nullptr, 60);
        }
    }

    return view;
}

class AutoPinMod final : public IMod {
public:
    const char* Id() const noexcept override { return "auto-pin"; }
    const char* DisplayName() const noexcept override { return "Plugin Auto-Pin"; }
    int Priority() const noexcept override { return 40; }

    ModActivationResult Activate(const ModContext& ctx) override {
        ModActivationResult res{};
        res.abiChecksTotal = 2;
        if (!ctx.hostPe || !ctx.cclGuiPe) {
            res.detail = "host PE or cclgui.dll unavailable";
            return res;
        }

        const auto& hostPe = *ctx.hostPe;
        const auto& guiPe = *ctx.cclGuiPe;

        uint8_t* setPinnedAddr = SignatureResolver::ResolvePattern(guiPe, kPatCclGuiSetPinned);
        uint8_t* findFrameAddr = SignatureResolver::ResolvePattern(guiPe, kPatCclGuiFindDetachedFrame);
        uint8_t* getActiveWinAddr = SignatureResolver::ResolvePattern(guiPe, kPatCclGuiGetActiveWindow);
        void* winMgr = getActiveWinAddr
            ? SignatureResolver::FindRipSingletonByCallSite(guiPe, getActiveWinAddr, 2)
            : nullptr;

        uint8_t* createViewAddr = SignatureResolver::ResolvePattern(hostPe, kPatPlugInEditorCreateView);
        uint8_t* restoreAddr = SignatureResolver::ResolvePattern(hostPe, kPatDeviceMgrRestore);
        uint8_t* followAddr = SignatureResolver::ResolvePattern(hostPe, kPatDeviceMgrFollow);

        if (!setPinnedAddr || !findFrameAddr || !getActiveWinAddr || !winMgr ||
            !createViewAddr || !restoreAddr || !followAddr) {
            res.detail = "missing cclgui or PlugInEditor signatures";
            return res;
        }

        const auto pAdj = SignatureResolver::VerifyAbiProbe(hostPe, createViewAddr, kProbeEditorThisAdjust);
        const auto pDev = SignatureResolver::VerifyAbiProbe(hostPe, createViewAddr, kProbeEditorDeviceRelOff);
        if (pAdj.ok) ++res.abiChecksPassed;
        if (pDev.ok) ++res.abiChecksPassed;
        if (!pAdj.ok || !pDev.ok) {
            res.detail = !pAdj.ok ? pAdj.reason : pDev.reason;
            return res;
        }

        g_deviceOffsetFromThisPlus88.store(static_cast<size_t>(pDev.extractedValue), std::memory_order_release);
        g_setPinnedFn = reinterpret_cast<CclGuiSetPinnedFn>(setPinnedAddr);
        g_findDetachedFrameFn = reinterpret_cast<CclGuiFindDetachedFrameFn>(findFrameAddr);
        g_getActiveWindowFn = reinterpret_cast<CclGuiGetActiveWindowFn>(getActiveWinAddr);
        g_windowManager = winMgr;

        const bool ok1 = HookRegistry::RegisterHook(
            Id(), "plugInEditorCreateView", createViewAddr,
            reinterpret_cast<void*>(&DetourPlugInEditorCreateView), g_createViewHook, HookPolicy::Exclusive, false);
        const bool ok2 = ok1 && HookRegistry::RegisterHook(
            Id(), "deviceMgrRestore", restoreAddr,
            reinterpret_cast<void*>(&DetourDeviceEditorManagerRestore), g_restoreHook, HookPolicy::Exclusive, false);
        const bool ok3 = ok2 && HookRegistry::RegisterHook(
            Id(), "deviceMgrFollow", followAddr,
            reinterpret_cast<void*>(&DetourDeviceEditorManagerFollow), g_followHook, HookPolicy::Exclusive, false);

        if (!ok3) {
            HookRegistry::DisableModHooks(Id(), true, 100);
            g_setPinnedFn = nullptr;
            g_findDetachedFrameFn = nullptr;
            g_getActiveWindowFn = nullptr;
            g_windowManager = nullptr;
            res.status = ModHealthStatus::Failed;
            res.detail = "failed to install auto-pin hooks";
            return res;
        }

        g_available.store(true, std::memory_order_release);
        res.status = ModHealthStatus::Active;
        res.installedHooks = 3;
        res.detail = "cclgui WindowManager + 3 editor lifecycle hooks active";
        return res;
    }

    void OnStateChanged(const StateSnapshot& state) override {
        const int mode = IsEnabledInState(state) ? state.GetInt("auto_pin_mode", 0, 2, 0) : 0;
        g_autoPinMode.store(mode, std::memory_order_release);
        const bool wantHooks = (mode > 0) && g_available.load(std::memory_order_acquire);
        HookRegistry::SetHookEnabled(g_createViewHook, wantHooks);
        HookRegistry::SetHookEnabled(g_restoreHook, wantHooks);
        HookRegistry::SetHookEnabled(g_followHook, wantHooks);
    }

    void OnPostDisable(bool /*isProcessTerminating*/) override {
        g_available.store(false, std::memory_order_release);
        g_setPinnedFn = nullptr;
        g_findDetachedFrameFn = nullptr;
        g_getActiveWindowFn = nullptr;
        g_windowManager = nullptr;
    }
};

} // namespace

} // namespace somf::mods::auto_pin

SOMF_REGISTER_MOD(somf::mods::auto_pin::AutoPinMod)
