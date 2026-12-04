#include "scale_hooks.h"

#include "host_offsets.h"
#include "inline_hook.h"
#include "state_sync.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <vector>
#include <windows.h>

namespace fsa {

namespace {

using DrawGridFn = void (*)(
    void* pitchScaleModel,
    void* graphics,
    const void* clipRect,
    uint32_t bgColor,
    uint64_t arg5,
    uint64_t arg6,
    uint64_t arg7);

using DrawKeyboardFn = void (*)(
    void* keyboardRenderer,
    void* pitchScaleModel,
    const void* bounds,
    void* graphics,
    const void* clipRect);

using DrawMusicTimeLineFn = void (*)(
    void* musicTimeLine,
    void* drawContext);

InlineHook g_drawGridHook;
InlineHook g_drawKeyboardHook;
InlineHook g_drawMusicBgHook;
InlineHook g_drawVertGridHook;
std::atomic<uintptr_t> g_musicTimeLineVtable{0};
std::atomic<bool> g_hooksActive{false};
std::atomic<int> g_activeDetourCalls{0};

// 仅在 MusicTimeLine::drawBackground 开启浅色卷帘的同步绘制期间生效
enum class LightPaletteKind : uint8_t {
    kNone = 0,
    kActive,
    kActiveLoop,
    kInactive,
    kInactiveLoop,
    kOutside,
};

thread_local LightPaletteKind g_activeLightDrawKind = LightPaletteKind::kNone;

// CCL Color 实测字节序为 0xAABBGGRR（见 cclgui.dll dodgerblue = 0xFFFF901E）
constexpr uint32_t MakeAbgr(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 0xFF) noexcept {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(r);
}

LightPaletteKind ClassifyMusicPalette(void* musicTimeLine, const uint8_t* palette) noexcept {
    if (!musicTimeLine || !palette) {
        return LightPaletteKind::kOutside;
    }
    const auto base = reinterpret_cast<uintptr_t>(musicTimeLine);
    const auto ptr = reinterpret_cast<uintptr_t>(palette);
    if (ptr < base) {
        return LightPaletteKind::kOutside;
    }
    const size_t delta = static_cast<size_t>(ptr - base);
    switch (delta) {
    case kMusicTimeLineActivePaletteOffset:
        return LightPaletteKind::kActive;
    case kMusicTimeLineActiveLoopPaletteOffset:
        return LightPaletteKind::kActiveLoop;
    case kMusicTimeLineInactivePaletteOffset:
        return LightPaletteKind::kInactive;
    case kMusicTimeLineInactiveLoopPaletteOffset:
        return LightPaletteKind::kInactiveLoop;
    case kMusicTimeLineBackgroundPaletteOffset:
    default:
        return LightPaletteKind::kOutside;
    }
}

void WriteU32(uint8_t* dst, size_t offset, uint32_t value) noexcept {
    std::memcpy(dst + offset, &value, sizeof(value));
}

// 构造旧版 Cubase 风格的浅色钢琴卷帘调色板（按 Cubase 实拍像素采样调校，保留宿主原线宽与计数）
void ApplyCubaseLightColors(uint8_t* palette, LightPaletteKind kind) noexcept {
    uint32_t blackRow = MakeAbgr(206, 206, 206); // #CECECE 黑键 / 调外行
    uint32_t whiteRow = MakeAbgr(230, 230, 230); // #E6E6E6 白键 / 调内行
    uint32_t gridNormal = MakeAbgr(0, 0, 0, 0x19); // 细分量化线 (~#CFCFCF on #E6E6E6)
    uint32_t gridBeat = MakeAbgr(0, 0, 0, 0x2E);   // 拍线 (~#BCBCBC on #E6E6E6)
    uint32_t gridBar = MakeAbgr(0, 0, 0, 0x4E);    // 小节线 (~#A0A0A0 on #E6E6E6)

    switch (kind) {
    case LightPaletteKind::kActive:
        break;
    case LightPaletteKind::kActiveLoop:
        // 循环区附加柔和冷蓝灰，便于辨认循环边界
        blackRow = MakeAbgr(200, 207, 216);
        whiteRow = MakeAbgr(223, 229, 236);
        break;
    case LightPaletteKind::kInactive:
        blackRow = MakeAbgr(192, 192, 192);
        whiteRow = MakeAbgr(214, 214, 214);
        gridNormal = MakeAbgr(0, 0, 0, 0x14);
        gridBeat = MakeAbgr(0, 0, 0, 0x26);
        gridBar = MakeAbgr(0, 0, 0, 0x40);
        break;
    case LightPaletteKind::kInactiveLoop:
        blackRow = MakeAbgr(186, 193, 202);
        whiteRow = MakeAbgr(208, 215, 224);
        gridNormal = MakeAbgr(0, 0, 0, 0x14);
        gridBeat = MakeAbgr(0, 0, 0, 0x26);
        gridBar = MakeAbgr(0, 0, 0, 0x40);
        break;
    case LightPaletteKind::kOutside:
    case LightPaletteKind::kNone:
    default:
        // Part 范围之外略暗一档，保持编辑边界清晰
        blackRow = MakeAbgr(182, 184, 188);
        whiteRow = MakeAbgr(198, 200, 204);
        gridNormal = MakeAbgr(0, 0, 0, 0x12);
        gridBeat = MakeAbgr(0, 0, 0, 0x20);
        gridBar = MakeAbgr(0, 0, 0, 0x38);
        break;
    }

    WriteU32(palette, kPaletteBlackKeyColorOffset, blackRow);
    WriteU32(palette, kPaletteWhiteKeyColorOffset, whiteRow);
    WriteU32(palette, kPaletteGridThickColorOffset, gridBeat);
    WriteU32(palette, kPaletteGridThick2ColorOffset, gridBar);
    WriteU32(palette, kPaletteGridNormalColorOffset, gridNormal);
}

uint32_t LightHorizontalLineBaseColor(LightPaletteKind kind) noexcept {
    // drawGrid 对该基色分别减去 ~4（普通音高线）和 ~11（八度/主音分隔线）
    switch (kind) {
    case LightPaletteKind::kActive:
        return MakeAbgr(194, 194, 194); // 普通线 #BEBEBE，八度/主音线 #B6B6B6
    case LightPaletteKind::kActiveLoop:
        return MakeAbgr(186, 192, 200);
    case LightPaletteKind::kInactive:
    case LightPaletteKind::kInactiveLoop:
        return MakeAbgr(180, 180, 180);
    case LightPaletteKind::kOutside:
    case LightPaletteKind::kNone:
    default:
        return MakeAbgr(168, 170, 174);
    }
}

class ScopedLightPalette {
public:
    ScopedLightPalette(void* musicTimeLine, void* drawContext, bool setThreadKind) noexcept
        : setThreadKind_(setThreadKind), prevKind_(g_activeLightDrawKind) {
        if (!musicTimeLine || !drawContext) {
            return;
        }
        auto** slot = reinterpret_cast<uint8_t**>(
            static_cast<uint8_t*>(drawContext) + kDrawContextPalettePtrOffset);
        uint8_t* orig = *slot;
        if (!orig) {
            return;
        }

        const LightPaletteKind kind = ClassifyMusicPalette(musicTimeLine, orig);
        std::memcpy(shadow_, orig, kMusicTimeLinePaletteSize);
        ApplyCubaseLightColors(shadow_, kind);

        slot_ = slot;
        orig_ = orig;
        *slot_ = shadow_;
        if (setThreadKind_) {
            g_activeLightDrawKind = kind;
        }
    }

    ~ScopedLightPalette() noexcept {
        if (setThreadKind_) {
            g_activeLightDrawKind = prevKind_;
        }
        if (slot_) {
            *slot_ = orig_;
        }
    }

    ScopedLightPalette(const ScopedLightPalette&) = delete;
    ScopedLightPalette& operator=(const ScopedLightPalette&) = delete;

private:
    alignas(16) uint8_t shadow_[kMusicTimeLinePaletteSize] = {};
    uint8_t** slot_ = nullptr;
    uint8_t* orig_ = nullptr;
    bool setThreadKind_ = false;
    LightPaletteKind prevKind_ = LightPaletteKind::kNone;
};

struct ActiveCallGuard {
    ActiveCallGuard() noexcept { g_activeDetourCalls.fetch_add(1, std::memory_order_acquire); }
    ~ActiveCallGuard() noexcept { g_activeDetourCalls.fetch_sub(1, std::memory_order_release); }
};

// 仅在同步绘制期间将 PitchScaleModel->scaleObj 替换为栈上影子拷贝（snap=1），
// 不修改宿主原始 MusicalScale 对象，保证音符输入、拖拽与音频线程始终读到原生 snap=0。
class ScopedShadowScale {
public:
    explicit ScopedShadowScale(void* pitchScaleModel) noexcept {
        if (!pitchScaleModel) {
            return;
        }
        auto** slot = reinterpret_cast<uint8_t**>(
            static_cast<uint8_t*>(pitchScaleModel) + kPitchScaleModelScaleOffset);
        uint8_t* orig = *slot;
        if (!orig) {
            return;
        }
        // 已处于 In Scale 折叠模式或原生 Snap 已开启时不干预
        if (orig[kScaleInScaleOnlyOffset] != 0 || orig[kScaleSnapOffset] != 0) {
            return;
        }

        std::memcpy(shadow_, orig, kScaleShadowCopySize);
        shadow_[kScaleSnapOffset] = 1;
        slot_ = slot;
        orig_ = orig;
        *slot_ = shadow_;
    }

    ~ScopedShadowScale() noexcept {
        if (slot_) {
            *slot_ = orig_;
        }
    }

    ScopedShadowScale(const ScopedShadowScale&) = delete;
    ScopedShadowScale& operator=(const ScopedShadowScale&) = delete;

private:
    alignas(16) uint8_t shadow_[kScaleShadowCopySize] = {};
    uint8_t** slot_ = nullptr;
    uint8_t* orig_ = nullptr;
};

// 仅在同步绘制琴键期间临时启用原生的主音左侧高亮标记（offset +0xF7）
class ScopedRootMarkFlag {
public:
    ScopedRootMarkFlag(void* keyboardRenderer, bool enable) noexcept {
        if (!keyboardRenderer || !enable) {
            return;
        }
        flagPtr_ = static_cast<uint8_t*>(keyboardRenderer) + kKeyboardRootMarkFlagOffset;
        origValue_ = *flagPtr_;
        if (origValue_ == 0) {
            *flagPtr_ = 1;
            modified_ = true;
        }
    }

    ~ScopedRootMarkFlag() noexcept {
        if (modified_ && flagPtr_) {
            *flagPtr_ = origValue_;
        }
    }

    ScopedRootMarkFlag(const ScopedRootMarkFlag&) = delete;
    ScopedRootMarkFlag& operator=(const ScopedRootMarkFlag&) = delete;

private:
    uint8_t* flagPtr_ = nullptr;
    uint8_t origValue_ = 0;
    bool modified_ = false;
};

void DetourDrawGrid(
    void* pitchScaleModel,
    void* graphics,
    const void* clipRect,
    uint32_t bgColor,
    uint64_t arg5,
    uint64_t arg6,
    uint64_t arg7) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DrawGridFn>(g_drawGridHook.Trampoline());
    if (!origFn) {
        return;
    }

    uint64_t effectiveLineBase = arg5;
    if (g_activeLightDrawKind != LightPaletteKind::kNone) {
        effectiveLineBase = LightHorizontalLineBaseColor(g_activeLightDrawKind);
    }

    if (StateSync::IsFollowScaleEnabled()) {
        ScopedShadowScale shadow(pitchScaleModel);
        origFn(pitchScaleModel, graphics, clipRect, bgColor, effectiveLineBase, arg6, arg7);
    } else {
        origFn(pitchScaleModel, graphics, clipRect, bgColor, effectiveLineBase, arg6, arg7);
    }
}

void DetourDrawMusicBackground(void* musicTimeLine, void* drawContext) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DrawMusicTimeLineFn>(g_drawMusicBgHook.Trampoline());
    if (!origFn) {
        return;
    }

    // 0x10BC280 仅由 MusicTimeLine 使用，运行时直接记录其真实 vtable 供垂直网格 Hook 精确过滤
    if (musicTimeLine) {
        const uintptr_t observed = *reinterpret_cast<const uintptr_t*>(musicTimeLine);
        if (observed != 0 && g_musicTimeLineVtable.load(std::memory_order_relaxed) != observed) {
            g_musicTimeLineVtable.store(observed, std::memory_order_release);
        }
    }

    if (StateSync::IsLightRollEnabled()) {
        ScopedLightPalette lightPalette(musicTimeLine, drawContext, true);
        origFn(musicTimeLine, drawContext);
    } else {
        origFn(musicTimeLine, drawContext);
    }
}

void DetourDrawVertGrid(void* timeLineView, void* drawContext) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DrawMusicTimeLineFn>(g_drawVertGridHook.Trampoline());
    if (!origFn) {
        return;
    }

    // drawVerticalGrid 为多个 TimeLine 视图共享，严格按 MusicTimeLine vtable 过滤，不影响力度轨/编曲轨
    const uintptr_t expectedVtable = g_musicTimeLineVtable.load(std::memory_order_acquire);
    if (StateSync::IsLightRollEnabled() && timeLineView && expectedVtable != 0 &&
        *reinterpret_cast<const uintptr_t*>(timeLineView) == expectedVtable) {
        ScopedLightPalette lightPalette(timeLineView, drawContext, false);
        origFn(timeLineView, drawContext);
    } else {
        origFn(timeLineView, drawContext);
    }
}

void DetourDrawKeyboard(
    void* keyboardRenderer,
    void* pitchScaleModel,
    const void* bounds,
    void* graphics,
    const void* clipRect) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DrawKeyboardFn>(g_drawKeyboardHook.Trampoline());
    if (!origFn) {
        return;
    }

    if (StateSync::IsFollowScaleEnabled() && pitchScaleModel) {
        ScopedShadowScale shadow(pitchScaleModel);
        ScopedRootMarkFlag rootMark(keyboardRenderer, StateSync::IsRootMarkEnabled());
        origFn(keyboardRenderer, pitchScaleModel, bounds, graphics, clipRect);
    } else {
        origFn(keyboardRenderer, pitchScaleModel, bounds, graphics, clipRect);
    }
}

bool VerifyHostVersion(HMODULE hostModule) {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(hostModule, exePath, MAX_PATH) == 0) {
        StateSync::Log("VerifyHostVersion: GetModuleFileNameW failed.");
        return false;
    }

    DWORD handle = 0;
    const DWORD infoSize = GetFileVersionInfoSizeW(exePath, &handle);
    if (infoSize == 0) {
        StateSync::Log("VerifyHostVersion: GetFileVersionInfoSizeW failed.");
        return false;
    }

    std::vector<uint8_t> infoBuf(infoSize);
    if (!GetFileVersionInfoW(exePath, 0, infoSize, infoBuf.data())) {
        StateSync::Log("VerifyHostVersion: GetFileVersionInfoW failed.");
        return false;
    }

    VS_FIXEDFILEINFO* fixedInfo = nullptr;
    UINT fixedLen = 0;
    if (!VerQueryValueW(infoBuf.data(), L"\\", reinterpret_cast<void**>(&fixedInfo), &fixedLen) || !fixedInfo) {
        StateSync::Log("VerifyHostVersion: VerQueryValueW(VS_FIXEDFILEINFO) failed.");
        return false;
    }

    const uint16_t major = HIWORD(fixedInfo->dwFileVersionMS);
    const uint16_t minor = LOWORD(fixedInfo->dwFileVersionMS);
    if (major != kHostVersionMajor || minor != kHostVersionMinor) {
        StateSync::LogFormat("Detected host fixed version %u.%u != %u.%u",
                             major, minor, kHostVersionMajor, kHostVersionMinor);
        return false;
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
    if (!VerQueryValueW(infoBuf.data(), subBlock, reinterpret_cast<void**>(&fileVersion), &fileVersionLen) ||
        !fileVersion) {
        StateSync::Log("VerifyHostVersion: VerQueryValueW(FileVersion) failed.");
        return false;
    }

    char utf8Ver[64] = {};
    WideCharToMultiByte(CP_UTF8, 0, fileVersion, -1, utf8Ver, static_cast<int>(sizeof(utf8Ver)), nullptr, nullptr);
    StateSync::LogFormat("Detected host FileVersion: %s", utf8Ver);
    return wcscmp(fileVersion, kExpectedFileVersion) == 0;
}

bool VerifySignatureAt(uint8_t* imageBase, uintptr_t rva, const uint8_t* expected, size_t size, const char* label) {
    if (std::memcmp(imageBase + rva, expected, size) != 0) {
        StateSync::LogFormat("Signature mismatch at %s (RVA 0x%llX); hooks aborted.",
                             label, static_cast<unsigned long long>(rva));
        return false;
    }
    return true;
}

} // namespace

bool ScaleHooks::Install() {
    if (g_hooksActive.load(std::memory_order_acquire)) {
        return true;
    }

    HMODULE hostModule = GetModuleHandleW(nullptr);
    if (!hostModule) {
        StateSync::Log("ScaleHooks::Install: GetModuleHandleW(nullptr) failed.");
        return false;
    }

    if (!VerifyHostVersion(hostModule)) {
        StateSync::Log("Host version does not match 8.2.0.114903; hooks stay disabled.");
        return false;
    }

    auto* imageBase = reinterpret_cast<uint8_t*>(hostModule);
    if (!VerifySignatureAt(imageBase, kRvaDrawGrid, kSigDrawGridPrologue, sizeof(kSigDrawGridPrologue), "drawGrid") ||
        !VerifySignatureAt(imageBase, kRvaDrawGridSnapCheck, kSigDrawGridSnapCheck, sizeof(kSigDrawGridSnapCheck), "drawGrid.snap") ||
        !VerifySignatureAt(imageBase, kRvaDrawKeyboard, kSigDrawKeyboardPrologue, sizeof(kSigDrawKeyboardPrologue), "drawKeyboard") ||
        !VerifySignatureAt(imageBase, kRvaDrawKeySnapCheck, kSigDrawKeySnapCheck, sizeof(kSigDrawKeySnapCheck), "drawKey.snap") ||
        !VerifySignatureAt(imageBase, kRvaDrawMusicBg, kSigDrawMusicBgPrologue, sizeof(kSigDrawMusicBgPrologue), "drawMusicBg") ||
        !VerifySignatureAt(imageBase, kRvaDrawVertGrid, kSigDrawVertGridPrologue, sizeof(kSigDrawVertGridPrologue), "drawVertGrid")) {
        return false;
    }

    g_musicTimeLineVtable.store(
        reinterpret_cast<uintptr_t>(imageBase + kRvaMusicTimeLineVtable),
        std::memory_order_release);

    if (!g_drawGridHook.Install(
            imageBase + kRvaDrawGrid,
            reinterpret_cast<void*>(&DetourDrawGrid),
            kSigDrawGridPrologue,
            sizeof(kSigDrawGridPrologue))) {
        StateSync::Log("Failed to install drawGrid hook.");
        return false;
    }

    if (!g_drawKeyboardHook.Install(
            imageBase + kRvaDrawKeyboard,
            reinterpret_cast<void*>(&DetourDrawKeyboard),
            kSigDrawKeyboardPrologue,
            sizeof(kSigDrawKeyboardPrologue))) {
        g_drawGridHook.Uninstall();
        StateSync::Log("Failed to install drawKeyboard hook.");
        return false;
    }

    if (!g_drawMusicBgHook.Install(
            imageBase + kRvaDrawMusicBg,
            reinterpret_cast<void*>(&DetourDrawMusicBackground),
            kSigDrawMusicBgPrologue,
            sizeof(kSigDrawMusicBgPrologue))) {
        g_drawKeyboardHook.Uninstall();
        g_drawGridHook.Uninstall();
        StateSync::Log("Failed to install drawMusicBg hook.");
        return false;
    }

    if (!g_drawVertGridHook.Install(
            imageBase + kRvaDrawVertGrid,
            reinterpret_cast<void*>(&DetourDrawVertGrid),
            kSigDrawVertGridPrologue,
            sizeof(kSigDrawVertGridPrologue))) {
        g_drawMusicBgHook.Uninstall();
        g_drawKeyboardHook.Uninstall();
        g_drawGridHook.Uninstall();
        StateSync::Log("Failed to install drawVertGrid hook.");
        return false;
    }

    g_hooksActive.store(true, std::memory_order_release);
    StateSync::Log("ScaleHooks installed successfully (drawGrid + drawKeyboard + drawMusicBg + drawVertGrid).");
    StateSync::RequestHostRepaint();
    return true;
}

void ScaleHooks::Uninstall() {
    if (!g_hooksActive.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    g_drawVertGridHook.Uninstall();
    g_drawMusicBgHook.Uninstall();
    g_drawKeyboardHook.Uninstall();
    g_drawGridHook.Uninstall();

    // 等待正在执行的绘制回调退出，确保安全卸载
    for (int i = 0; i < 100 && g_activeDetourCalls.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(5);
    }

    StateSync::Log("ScaleHooks uninstalled and original bytes restored.");
}

bool ScaleHooks::IsInstalled() noexcept {
    return g_hooksActive.load(std::memory_order_acquire);
}

} // namespace fsa
