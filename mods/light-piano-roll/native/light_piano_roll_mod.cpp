#include "somf/mod_api.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <sstream>

namespace somf::mods::light_piano_roll {

namespace {

// AOB 签名定义
constexpr BytePattern kPatDrawGrid = {
    "lightRoll.drawGrid", 0x10D2650,
    "48 8B C4 48 89 58 20 48 89 50 10 55 56 57 41 54 41 55 41 56 41 57 "
    "48 8D 68 B9 48 81 EC 00 01 00 00 0F 29 70 B8 0F 29 78 A8 "
    "41 8B D9 49 8B F0 4C 8B E2 4C 8B F1 48 8B 39 33 D2 FF 97 B0 00 00 00"
};

constexpr BytePattern kPatDrawMusicBg = {
    "lightRoll.drawMusicBg", 0x10BC280,
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 74 24 20 55 48 8B EC 48 83 EC 60 "
    "48 8B FA 48 8B F1 48 8B 0A 48 8B 01 4C 8B 48 78 48 8B 42 20 "
    "44 8B 00 45 33 F6 44 89 75 E0 C7 45 E4 00 00 00"
};

constexpr BytePattern kPatDrawVertGrid = {
    "lightRoll.drawVertGrid", 0x10E12A0,
    "48 89 5C 24 08 57 48 83 EC 20 48 81 C1 E0 00 00 00 48 8B DA 48 8B 01 FF 50 18 "
    "33 D2 48 8D 78 40 48 8B 40 40 48 8B CF FF 90 98 00 00 00 "
    "48 85 C0 75 0E 48 8B 07 33 D2 48 8B CF FF 90 98 00 00 00"
};

constexpr BytePattern kPatUpdateCursorColor = {
    "lightRoll.updateCursorColor", 0x1045D20,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 40 "
    "48 8B D9 48 8B 41 50 48 8B 88 E8 02 00 00 48 83 BB 00 01 00 00 00 "
    "0F 84 ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 FF 90 A8 00"
};

constexpr BytePattern kPatCursorSpriteSetColor = {
    "lightRoll.cursorSpriteSetColor", 0x1482910,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 "
    "4C 8B F2 48 8B D9 48 8B 49 38 48 85 C9 0F 84 ?? ?? ?? ?? "
    "48 8B 01 FF 50 28 48 8D 78 F0 33 ED 48 85 C0 48 0F 44 FD"
};

// ABI 偏移契约探针（验证关键结构偏移而非仅匹配函数序言）
constexpr AbiOffsetProbe kProbeDrawContextPalette = {
    "drawContext.palettePtr(+0x20)",
    "48 8B 42 ?? 44 8B 00",
    0x80, 3, 1, false, 0x20, true, 0, 0
};

constexpr AbiOffsetProbe kProbeCursorRecorderOff = {
    "hostContext.recorder(+0x2E8)",
    "48 8B 88 ?? ?? ?? ?? 48 83 BB",
    0x60, 3, 4, false, 0x2E8, true, 0, 0
};

constexpr AbiOffsetProbe kProbeCursorSpriteOff = {
    "timeLineView.cursorSprite(+0x100)",
    "48 83 BB ?? ?? ?? ?? 00 0F 84",
    0x60, 3, 4, false, 0x100, true, 0, 0
};

constexpr AbiOffsetProbe kProbeIsRecordingSlot = {
    "recorder.isRecording(+0xA8)",
    "48 8B 01 FF 90 ?? ?? ?? ??",
    0x80, 5, 4, false, 0xA8, true, 0, 0
};

constexpr AbiOffsetProbe kProbeCursorSpriteColorField = {
    "cursorSprite.brushColor(+0x1C)",
    "8B 57 ?? 44 8B C2",
    0x80, 2, 1, false, 0x1C, true, 0, 0
};

// 调色板与播放线布局常量（由上述 ABI 探针与动态虚表定位印证）
constexpr size_t kMusicTimeLineDrawBgVtableOffset = 0x158;
constexpr size_t kDrawContextPalettePtrOffset = 0x20;
constexpr size_t kMusicTimeLineActivePaletteOffset = 0x140;
constexpr size_t kMusicTimeLineInactivePaletteOffset = 0x174;
constexpr size_t kMusicTimeLineBackgroundPaletteOffset = 0x1A8;
constexpr size_t kMusicTimeLineActiveLoopPaletteOffset = 0x1DC;
constexpr size_t kMusicTimeLineInactiveLoopPaletteOffset = 0x210;
constexpr size_t kMusicTimeLinePaletteSize = 0x34;
constexpr size_t kPaletteBlackKeyColorOffset = 0x00;
constexpr size_t kPaletteWhiteKeyColorOffset = 0x04;
constexpr size_t kPaletteGridThickColorOffset = 0x0C;
constexpr size_t kPaletteGridThick2ColorOffset = 0x18;
constexpr size_t kPaletteGridNormalColorOffset = 0x24;

constexpr size_t kTimeLineViewHostContextOffset = 0x50;
constexpr size_t kHostContextRecorderOffset = 0x2E8;
constexpr size_t kRecorderIsRecordingVtableOffset = 0xA8;
constexpr size_t kTimeLineViewCursorSpriteOffset = 0x100;
constexpr size_t kTimeLineViewAuxCursorSpriteOffset = 0x108;
constexpr size_t kCursorSpriteInnerOffset = 0x38;
constexpr size_t kCursorSpriteGetHolderVtableOffset = 0x28;
constexpr size_t kCursorSpriteBrushColorOffset = 0x1C;

using DrawGridFn = void (*)(void*, void*, const void*, uint32_t, uint64_t, uint64_t, uint64_t);
using DrawMusicTimeLineFn = void (*)(void*, void*);
using UpdateCursorColorFn = void (*)(void*);
using CursorSpriteSetColorFn = void (*)(void*, const uint32_t*);

enum class LightPaletteKind : uint8_t {
    kNone = 0,
    kActive,
    kActiveLoop,
    kInactive,
    kInactiveLoop,
    kOutside,
};

enum class CursorThemeState : uint8_t {
    kNative = 0,      // 未修改过光标色，或已彻底恢复原生色
    kDarkApplied = 1, // 浅色主题下已将播放线设为深炭黑
    kRestoring = 2,   // 切回默认主题/关闭 Mod 后的短暂恢复窗口：恢复全部可见视图后立即物理脱钩
};

HookHandle g_drawMusicBgHook;
HookHandle g_drawVertGridHook;
HookHandle g_drawGridHook;
HookHandle g_updateCursorHook;
CursorSpriteSetColorFn g_cursorSpriteSetColorFn = nullptr;
UpdateCursorColorFn g_rawUpdateCursorFn = nullptr;

std::atomic<int> g_pianoRollTheme{0};
std::atomic<uintptr_t> g_musicTimeLineVtable{0};
std::atomic<uint8_t> g_cursorState{static_cast<uint8_t>(CursorThemeState::kNative)};
std::atomic<bool> g_cursorColorReadSafe{false};
std::atomic<uint32_t> g_savedMainCursorColor{0};
std::atomic<uint32_t> g_savedAuxCursorColor{0};
std::atomic<uint32_t> g_restoreGen{0};
std::atomic<bool> g_restoreDetachScheduled{false};

thread_local LightPaletteKind g_activeLightDrawKind = LightPaletteKind::kNone;
thread_local int g_activeLightDrawTheme = 0;

constexpr uint32_t MakeAbgr(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 0xFF) noexcept {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(r);
}

constexpr uint32_t kDarkCursorColor = MakeAbgr(20, 24, 30);
constexpr uint32_t kFallbackLightAuxColor = MakeAbgr(220, 220, 220);

template <typename Fn>
Fn GetVtableMethod(void* obj, size_t offset) noexcept {
    auto* vtable = *reinterpret_cast<uint8_t* const*>(obj);
    return *reinterpret_cast<Fn const*>(vtable + offset);
}

void WriteU32(uint8_t* dst, size_t offset, uint32_t value) noexcept {
    std::memcpy(dst + offset, &value, sizeof(value));
}

LightPaletteKind ClassifyMusicPalette(void* musicTimeLine, const uint8_t* palette) noexcept {
    if (!musicTimeLine || !palette) return LightPaletteKind::kOutside;
    const auto base = reinterpret_cast<uintptr_t>(musicTimeLine);
    const auto ptr = reinterpret_cast<uintptr_t>(palette);
    if (ptr < base) return LightPaletteKind::kOutside;
    switch (static_cast<size_t>(ptr - base)) {
        case kMusicTimeLineActivePaletteOffset: return LightPaletteKind::kActive;
        case kMusicTimeLineActiveLoopPaletteOffset: return LightPaletteKind::kActiveLoop;
        case kMusicTimeLineInactivePaletteOffset: return LightPaletteKind::kInactive;
        case kMusicTimeLineInactiveLoopPaletteOffset: return LightPaletteKind::kInactiveLoop;
        case kMusicTimeLineBackgroundPaletteOffset:
        default: return LightPaletteKind::kOutside;
    }
}

void ApplyLightThemeColors(uint8_t* palette, int theme, LightPaletteKind kind) noexcept {
    uint32_t blackRow = MakeAbgr(220, 220, 220);
    uint32_t whiteRow = MakeAbgr(242, 242, 242);
    uint32_t gridNormal = MakeAbgr(0, 0, 0, 0x1A);
    uint32_t gridBeat = MakeAbgr(0, 0, 0, 0x42);
    uint32_t gridBar = MakeAbgr(0, 0, 0, 0x96);

    if (theme == 2) {
        blackRow = MakeAbgr(219, 213, 200);
        whiteRow = MakeAbgr(239, 235, 226);
        gridNormal = MakeAbgr(0, 0, 0, 0x18);
        gridBeat = MakeAbgr(0, 0, 0, 0x3C);
        gridBar = MakeAbgr(0, 0, 0, 0x8A);
    } else if (theme == 3) {
        blackRow = MakeAbgr(214, 214, 214);
        whiteRow = MakeAbgr(247, 247, 247);
        gridNormal = MakeAbgr(0, 0, 0, 0x1E);
        gridBeat = MakeAbgr(0, 0, 0, 0x4A);
        gridBar = MakeAbgr(0, 0, 0, 0xA8);
    }

    switch (kind) {
        case LightPaletteKind::kActive:
            break;
        case LightPaletteKind::kActiveLoop:
            if (theme == 2) {
                blackRow = MakeAbgr(213, 213, 209);
                whiteRow = MakeAbgr(234, 235, 232);
            } else if (theme == 3) {
                blackRow = MakeAbgr(208, 216, 226);
                whiteRow = MakeAbgr(239, 245, 252);
            } else {
                blackRow = MakeAbgr(213, 221, 232);
                whiteRow = MakeAbgr(235, 241, 248);
            }
            break;
        case LightPaletteKind::kInactive:
            if (theme == 2) {
                blackRow = MakeAbgr(205, 200, 190);
                whiteRow = MakeAbgr(224, 220, 212);
            } else {
                blackRow = MakeAbgr(206, 206, 206);
                whiteRow = MakeAbgr(226, 226, 226);
            }
            gridNormal = MakeAbgr(0, 0, 0, 0x16);
            gridBeat = MakeAbgr(0, 0, 0, 0x34);
            gridBar = MakeAbgr(0, 0, 0, 0x7A);
            break;
        case LightPaletteKind::kInactiveLoop:
            blackRow = MakeAbgr(200, 207, 216);
            whiteRow = MakeAbgr(220, 227, 236);
            gridNormal = MakeAbgr(0, 0, 0, 0x16);
            gridBeat = MakeAbgr(0, 0, 0, 0x34);
            gridBar = MakeAbgr(0, 0, 0, 0x7A);
            break;
        case LightPaletteKind::kOutside:
        case LightPaletteKind::kNone:
        default:
            if (theme == 2) {
                blackRow = MakeAbgr(195, 192, 185);
                whiteRow = MakeAbgr(211, 208, 202);
            } else {
                blackRow = MakeAbgr(196, 198, 202);
                whiteRow = MakeAbgr(212, 214, 218);
            }
            gridNormal = MakeAbgr(0, 0, 0, 0x14);
            gridBeat = MakeAbgr(0, 0, 0, 0x2C);
            gridBar = MakeAbgr(0, 0, 0, 0x68);
            break;
    }

    WriteU32(palette, kPaletteBlackKeyColorOffset, blackRow);
    WriteU32(palette, kPaletteWhiteKeyColorOffset, whiteRow);
    WriteU32(palette, kPaletteGridThickColorOffset, gridBeat);
    WriteU32(palette, kPaletteGridThick2ColorOffset, gridBar);
    WriteU32(palette, kPaletteGridNormalColorOffset, gridNormal);
}

uint32_t LightHorizontalLineBaseColor(int theme, LightPaletteKind kind) noexcept {
    switch (kind) {
        case LightPaletteKind::kActive:
            if (theme == 2) return MakeAbgr(200, 195, 185);
            if (theme == 3) return MakeAbgr(198, 198, 198);
            return MakeAbgr(204, 204, 204);
        case LightPaletteKind::kActiveLoop:
            return (theme == 2) ? MakeAbgr(194, 194, 191) : MakeAbgr(196, 202, 210);
        case LightPaletteKind::kInactive:
        case LightPaletteKind::kInactiveLoop:
            return (theme == 2) ? MakeAbgr(188, 184, 176) : MakeAbgr(190, 190, 190);
        case LightPaletteKind::kOutside:
        case LightPaletteKind::kNone:
        default:
            return (theme == 2) ? MakeAbgr(178, 175, 169) : MakeAbgr(178, 180, 184);
    }
}

class ScopedLightPalette {
public:
    ScopedLightPalette(void* musicTimeLine, void* drawContext, int theme, bool setThreadKind) noexcept
        : setThreadKind_(setThreadKind),
          prevKind_(g_activeLightDrawKind),
          prevTheme_(g_activeLightDrawTheme) {
        if (!musicTimeLine || !drawContext || theme <= 0) return;
        auto** slot = reinterpret_cast<uint8_t**>(
            static_cast<uint8_t*>(drawContext) + kDrawContextPalettePtrOffset);
        uint8_t* orig = *slot;
        if (!orig) return;

        const LightPaletteKind kind = ClassifyMusicPalette(musicTimeLine, orig);
        std::memcpy(shadow_, orig, kMusicTimeLinePaletteSize);
        ApplyLightThemeColors(shadow_, theme, kind);

        slot_ = slot;
        orig_ = orig;
        *slot_ = shadow_;
        if (setThreadKind_) {
            g_activeLightDrawKind = kind;
            g_activeLightDrawTheme = theme;
        }
    }

    ~ScopedLightPalette() noexcept {
        if (setThreadKind_) {
            g_activeLightDrawKind = prevKind_;
            g_activeLightDrawTheme = prevTheme_;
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
    int prevTheme_ = 0;
};

bool IsMusicTimeLineObject(void* obj) noexcept {
    const uintptr_t expectedVtable = g_musicTimeLineVtable.load(std::memory_order_acquire);
    return obj && expectedVtable != 0 &&
           *reinterpret_cast<const uintptr_t*>(obj) == expectedVtable;
}

bool IsTimeLineRecording(void* timeLineView) noexcept {
    if (!timeLineView) return false;
    void* hostCtx = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(timeLineView) + kTimeLineViewHostContextOffset);
    if (!hostCtx) return false;
    void* recorder = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(hostCtx) + kHostContextRecorderOffset);
    if (!recorder) return false;
    using IsRecordingFn = bool (*)(void*);
    return GetVtableMethod<IsRecordingFn>(recorder, kRecorderIsRecordingVtableOffset)(recorder);
}

bool ReadCursorSpriteColor(void* cursorSprite, uint32_t& outColor) noexcept {
    if (!cursorSprite || !g_cursorColorReadSafe.load(std::memory_order_acquire)) {
        return false;
    }
    void* inner = *reinterpret_cast<void**>(static_cast<uint8_t*>(cursorSprite) + kCursorSpriteInnerOffset);
    if (!inner) return false;
    using GetHolderFn = uint8_t* (*)(void*);
    uint8_t* holder = GetVtableMethod<GetHolderFn>(inner, kCursorSpriteGetHolderVtableOffset)(inner);
    if (!holder) return false;
    const uint8_t* brush = holder - 0x10;
    std::memcpy(&outColor, brush + kCursorSpriteBrushColorOffset, sizeof(outColor));
    return true;
}

void UiFinalizeCursorRestoreTask(void* userData) {
    const uint32_t expectedGen = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(userData));
    g_restoreDetachScheduled.store(false, std::memory_order_release);
    if (g_pianoRollTheme.load(std::memory_order_acquire) == 0 &&
        g_restoreGen.load(std::memory_order_acquire) == expectedGen &&
        g_cursorState.load(std::memory_order_acquire) == static_cast<uint8_t>(CursorThemeState::kRestoring)) {
        g_cursorState.store(static_cast<uint8_t>(CursorThemeState::kNative), std::memory_order_release);
        HookRegistry::SetHookEnabled(g_drawMusicBgHook, false);
    }
}

void ApplyDarkPlayheadCursorIfNeeded(void* musicTimeLine) noexcept {
    if (!musicTimeLine || !g_cursorSpriteSetColorFn) {
        return;
    }
    auto* base = static_cast<uint8_t*>(musicTimeLine);
    void* mainCursor = *reinterpret_cast<void**>(base + kTimeLineViewCursorSpriteOffset);
    void* auxCursor = *reinterpret_cast<void**>(base + kTimeLineViewAuxCursorSpriteOffset);

    // 极速热路径：若主/辅光标色均已是深炭黑，直接返回（零 IsTimeLineRecording 虚调用与设色调用）
    uint32_t mainColor = 0;
    uint32_t auxColor = 0;
    const bool hasMainColor = mainCursor && ReadCursorSpriteColor(mainCursor, mainColor);
    const bool hasAuxColor = auxCursor && ReadCursorSpriteColor(auxCursor, auxColor);
    const bool mainNeedsSet = mainCursor && (!hasMainColor || mainColor != kDarkCursorColor);
    const bool auxNeedsSet = auxCursor && (!hasAuxColor || auxColor != kDarkCursorColor);
    if (!mainNeedsSet && !auxNeedsSet) {
        return;
    }

    if (IsTimeLineRecording(musicTimeLine)) {
        return;
    }

    bool applied = false;
    if (mainNeedsSet) {
        if (hasMainColor && mainColor != kDarkCursorColor &&
            g_savedMainCursorColor.load(std::memory_order_relaxed) == 0) {
            g_savedMainCursorColor.store(mainColor, std::memory_order_release);
        }
        g_cursorSpriteSetColorFn(mainCursor, &kDarkCursorColor);
        applied = true;
    }
    // 同步处理 +0x108 的定位/返回起点光标（Z-order 在 +0x100 上层，避免停止态重合时浅色盖住深炭黑）
    if (auxNeedsSet) {
        if (hasAuxColor && auxColor != kDarkCursorColor &&
            g_savedAuxCursorColor.load(std::memory_order_relaxed) == 0) {
            g_savedAuxCursorColor.store(auxColor, std::memory_order_release);
        }
        g_cursorSpriteSetColorFn(auxCursor, &kDarkCursorColor);
        applied = true;
    }
    if (applied) {
        g_cursorState.store(static_cast<uint8_t>(CursorThemeState::kDarkApplied), std::memory_order_release);
    }
}

void RestoreNativePlayheadCursor(void* musicTimeLine) noexcept {
    if (!musicTimeLine) return;
    auto* base = static_cast<uint8_t*>(musicTimeLine);
    void* mainCursor = *reinterpret_cast<void**>(base + kTimeLineViewCursorSpriteOffset);
    void* auxCursor = *reinterpret_cast<void**>(base + kTimeLineViewAuxCursorSpriteOffset);

    uint32_t mainColor = 0;
    const bool hasMainColor = mainCursor && ReadCursorSpriteColor(mainCursor, mainColor);
    if (mainCursor && (!hasMainColor || mainColor == kDarkCursorColor)) {
        UpdateCursorColorFn nativeUpdate = g_updateCursorHook.IsEnabled()
            ? g_updateCursorHook.Next<UpdateCursorColorFn>()
            : g_rawUpdateCursorFn;
        if (nativeUpdate) {
            nativeUpdate(musicTimeLine);
        }
        // 兜底：若宿主原函数因状态未刷新导致主光标仍为深炭黑，直接回写改色前记录的宿主原色
        uint32_t afterMainColor = 0;
        if (g_cursorSpriteSetColorFn && !IsTimeLineRecording(musicTimeLine) &&
            ReadCursorSpriteColor(mainCursor, afterMainColor) && afterMainColor == kDarkCursorColor) {
            const uint32_t savedMain = g_savedMainCursorColor.load(std::memory_order_acquire);
            if (savedMain != 0 && savedMain != kDarkCursorColor) {
                g_cursorSpriteSetColorFn(mainCursor, &savedMain);
            }
        }
    }

    if (auxCursor && g_cursorSpriteSetColorFn) {
        uint32_t auxColor = 0;
        const bool hasAuxColor = ReadCursorSpriteColor(auxCursor, auxColor);
        if (!hasAuxColor || auxColor == kDarkCursorColor) {
            uint32_t savedAux = g_savedAuxCursorColor.load(std::memory_order_acquire);
            if (savedAux == 0 || savedAux == kDarkCursorColor) {
                savedAux = kFallbackLightAuxColor;
            }
            g_cursorSpriteSetColorFn(auxCursor, &savedAux);
        }
    }

    // 延后 250ms 彻底物理脱钩 drawMusicBg，给同窗口/多编辑器中的所有 MusicTimeLine 充足的还原时机
    if (!g_restoreDetachScheduled.exchange(true, std::memory_order_acq_rel)) {
        const uint32_t gen = g_restoreGen.load(std::memory_order_acquire);
        if (HostBridge::EnsureUiDispatcherOnCurrentThread()) {
            if (!HostBridge::PostUiTask(
                    &UiFinalizeCursorRestoreTask,
                    reinterpret_cast<void*>(static_cast<uintptr_t>(gen)),
                    250)) {
                g_restoreDetachScheduled.store(false, std::memory_order_release);
            }
        } else {
            g_restoreDetachScheduled.store(false, std::memory_order_release);
        }
    }
}

void DetourDrawGridLightLines(
    void* pitchScaleModel,
    void* graphics,
    const void* clipRect,
    uint32_t bgColor,
    uint64_t arg5,
    uint64_t arg6,
    uint64_t arg7) {
    ScopedHookCall guard(g_drawGridHook);
    auto origFn = g_drawGridHook.Next<DrawGridFn>();
    if (!origFn) return;
    if (!guard.ShouldRun()) {
        origFn(pitchScaleModel, graphics, clipRect, bgColor, arg5, arg6, arg7);
        return;
    }

    uint64_t effectiveLineBase = arg5;
    if (g_activeLightDrawKind != LightPaletteKind::kNone && g_activeLightDrawTheme > 0) {
        effectiveLineBase = LightHorizontalLineBaseColor(g_activeLightDrawTheme, g_activeLightDrawKind);
    }
    origFn(pitchScaleModel, graphics, clipRect, bgColor, effectiveLineBase, arg6, arg7);
}

void DetourDrawMusicBackground(void* musicTimeLine, void* drawContext) {
    ScopedHookCall guard(g_drawMusicBgHook);
    auto origFn = g_drawMusicBgHook.Next<DrawMusicTimeLineFn>();
    if (!origFn) return;
    if (!guard.ShouldRun()) {
        origFn(musicTimeLine, drawContext);
        return;
    }

    if (musicTimeLine) {
        const uintptr_t observed = *reinterpret_cast<const uintptr_t*>(musicTimeLine);
        if (observed != 0 && g_musicTimeLineVtable.load(std::memory_order_relaxed) != observed) {
            g_musicTimeLineVtable.store(observed, std::memory_order_release);
        }
    }

    const int theme = g_pianoRollTheme.load(std::memory_order_relaxed);
    if (theme > 0) {
        ApplyDarkPlayheadCursorIfNeeded(musicTimeLine);
        ScopedLightPalette lightPalette(musicTimeLine, drawContext, theme, true);
        origFn(musicTimeLine, drawContext);
    } else {
        if (g_cursorState.load(std::memory_order_acquire) != static_cast<uint8_t>(CursorThemeState::kNative)) {
            RestoreNativePlayheadCursor(musicTimeLine);
        }
        origFn(musicTimeLine, drawContext);
    }
}

void DetourDrawVertGrid(void* timeLineView, void* drawContext) {
    ScopedHookCall guard(g_drawVertGridHook);
    auto origFn = g_drawVertGridHook.Next<DrawMusicTimeLineFn>();
    if (!origFn) return;
    if (!guard.ShouldRun()) {
        origFn(timeLineView, drawContext);
        return;
    }

    const int theme = g_pianoRollTheme.load(std::memory_order_relaxed);
    if (theme > 0 && IsMusicTimeLineObject(timeLineView)) {
        ScopedLightPalette lightPalette(timeLineView, drawContext, theme, false);
        origFn(timeLineView, drawContext);
    } else {
        origFn(timeLineView, drawContext);
    }
}

void DetourUpdateCursorColor(void* timeLineView) {
    ScopedHookCall guard(g_updateCursorHook);
    auto origFn = g_updateCursorHook.Next<UpdateCursorColorFn>();
    if (!origFn) return;
    if (!guard.ShouldRun()) {
        origFn(timeLineView);
        return;
    }

    if (g_pianoRollTheme.load(std::memory_order_relaxed) > 0 &&
        IsMusicTimeLineObject(timeLineView) &&
        !IsTimeLineRecording(timeLineView)) {
        // 浅色主题非录音态直接设为深炭黑，避免先调 origFn 刷白再改黑导致同帧两次 Sprite 失效重绘
        if (g_savedMainCursorColor.load(std::memory_order_relaxed) == 0) {
            origFn(timeLineView);
        }
        ApplyDarkPlayheadCursorIfNeeded(timeLineView);
        return;
    }

    origFn(timeLineView);
}

class LightPianoRollMod final : public IMod {
public:
    const char* Id() const noexcept override { return "light-piano-roll"; }
    const char* DisplayName() const noexcept override { return "Light Piano Roll"; }
    int Priority() const noexcept override { return 20; }

    ModActivationResult Activate(const ModContext& ctx) override {
        ModActivationResult res{};
        if (!ctx.hostPe) {
            res.detail = "host PE unavailable";
            return res;
        }

        const auto& pe = *ctx.hostPe;
        uint8_t* bgAddr = SignatureResolver::ResolvePattern(pe, kPatDrawMusicBg);
        uint8_t* vgAddr = SignatureResolver::ResolvePattern(pe, kPatDrawVertGrid);
        uint8_t* gridAddr = SignatureResolver::ResolvePattern(pe, kPatDrawGrid);

        res.abiChecksTotal = 5;
        if (!bgAddr || !vgAddr) {
            res.detail = "drawMusicBg/drawVertGrid signature missing";
            return res;
        }

        const auto palProbe = SignatureResolver::VerifyAbiProbe(pe, bgAddr, kProbeDrawContextPalette);
        if (!palProbe.ok) {
            res.detail = palProbe.reason;
            return res;
        }
        res.abiChecksPassed += 1;

        const uintptr_t vt = SignatureResolver::FindVtableByAdjacentSlots(
            pe, bgAddr, vgAddr, kMusicTimeLineDrawBgVtableOffset);
        if (vt != 0) {
            g_musicTimeLineVtable.store(vt, std::memory_order_release);
        }

        const bool okBg = HookRegistry::RegisterHook(
            Id(), "drawMusicBg", bgAddr, reinterpret_cast<void*>(&DetourDrawMusicBackground),
            g_drawMusicBgHook, HookPolicy::Exclusive, false);
        const bool okVg = okBg && HookRegistry::RegisterHook(
            Id(), "drawVertGrid", vgAddr, reinterpret_cast<void*>(&DetourDrawVertGrid),
            g_drawVertGridHook, HookPolicy::Exclusive, false);

        if (!okVg) {
            HookRegistry::DisableModHooks(Id(), true, 100);
            res.status = ModHealthStatus::Failed;
            res.detail = "failed to install palette hooks";
            return res;
        }
        res.installedHooks += 2;

        // 通过 HookPolicy::Chainable 与 scale-assistant 链式共享 drawGrid 入口，互不冲突
        bool gridLineReady = false;
        if (gridAddr && HookRegistry::RegisterHook(
                Id(), "drawGrid.lightLines", gridAddr, reinterpret_cast<void*>(&DetourDrawGridLightLines),
                g_drawGridHook, HookPolicy::Chainable, false)) {
            gridLineReady = true;
            res.installedHooks += 1;
        }

        // 可选子能力：深炭黑播放线（带 4 项 ABI 探针，含原色读取保护）
        bool cursorReady = false;
        uint8_t* updCursorAddr = SignatureResolver::ResolvePattern(pe, kPatUpdateCursorColor);
        uint8_t* setCursorAddr = SignatureResolver::ResolvePattern(pe, kPatCursorSpriteSetColor);
        if (updCursorAddr && setCursorAddr) {
            const auto pRec = SignatureResolver::VerifyAbiProbe(pe, updCursorAddr, kProbeCursorRecorderOff);
            const auto pSpr = SignatureResolver::VerifyAbiProbe(pe, updCursorAddr, kProbeCursorSpriteOff);
            const auto pIso = SignatureResolver::VerifyAbiProbe(pe, updCursorAddr, kProbeIsRecordingSlot);
            const auto pCol = SignatureResolver::VerifyAbiProbe(pe, setCursorAddr, kProbeCursorSpriteColorField);
            if (pRec.ok) ++res.abiChecksPassed;
            if (pSpr.ok) ++res.abiChecksPassed;
            if (pIso.ok) ++res.abiChecksPassed;
            if (pCol.ok) {
                ++res.abiChecksPassed;
                g_cursorColorReadSafe.store(true, std::memory_order_release);
            }

            if (pRec.ok && pSpr.ok && pIso.ok) {
                g_cursorSpriteSetColorFn = reinterpret_cast<CursorSpriteSetColorFn>(setCursorAddr);
                g_rawUpdateCursorFn = reinterpret_cast<UpdateCursorColorFn>(updCursorAddr);
                if (HookRegistry::RegisterHook(
                        Id(), "updateCursorColor", updCursorAddr,
                        reinterpret_cast<void*>(&DetourUpdateCursorColor),
                        g_updateCursorHook, HookPolicy::Exclusive, false)) {
                    cursorReady = true;
                    res.installedHooks += 1;
                } else {
                    g_cursorSpriteSetColorFn = nullptr;
                    g_rawUpdateCursorFn = nullptr;
                }
            }
        }

        res.status = (gridLineReady && cursorReady) ? ModHealthStatus::Active : ModHealthStatus::Degraded;
        std::ostringstream oss;
        oss << "palette=1, gridLines=" << (gridLineReady ? 1 : 0) << ", darkCursor=" << (cursorReady ? 1 : 0);
        res.detail = oss.str();
        return res;
    }

    bool DeferHookDisableOnUnload() const noexcept override {
        return g_cursorState.load(std::memory_order_acquire) != static_cast<uint8_t>(CursorThemeState::kNative);
    }

    void OnStateChanged(const StateSnapshot& state) override {
        int theme = 0;
        if (IsEnabledInState(state)) {
            theme = state.GetInt("piano_roll_theme", 0, 3, -1);
            if (theme < 0 && state.Has("light_piano_roll")) {
                theme = state.GetBool("light_piano_roll", false) ? 1 : 0;
            }
            if (theme < 0) theme = 0;
        }

        g_pianoRollTheme.store(theme, std::memory_order_release);
        if (theme > 0) {
            g_restoreGen.fetch_add(1, std::memory_order_acq_rel);
            g_restoreDetachScheduled.store(false, std::memory_order_release);
            HookRegistry::SetHookEnabled(g_drawMusicBgHook, true);
            HookRegistry::SetHookEnabled(g_drawVertGridHook, true);
            if (g_drawGridHook.IsRegistered()) {
                HookRegistry::SetHookEnabled(g_drawGridHook, true);
            }
            if (g_updateCursorHook.IsRegistered()) {
                HookRegistry::SetHookEnabled(g_updateCursorHook, true);
            }
            return;
        }

        // 默认深色主题或 Mod 已关闭：立即物理脱钩 3 个非恢复 Hook
        HookRegistry::SetHookEnabled(g_drawVertGridHook, false);
        if (g_drawGridHook.IsRegistered()) {
            HookRegistry::SetHookEnabled(g_drawGridHook, false);
        }
        if (g_updateCursorHook.IsRegistered()) {
            HookRegistry::SetHookEnabled(g_updateCursorHook, false);
        }

        const auto curState = static_cast<CursorThemeState>(g_cursorState.load(std::memory_order_acquire));
        if (curState == CursorThemeState::kNative) {
            // 从未涂黑过播放线：立刻物理脱钩 drawMusicBg，0 延迟、0 Hook 开销
            HookRegistry::SetHookEnabled(g_drawMusicBgHook, false);
        } else {
            // 曾涂黑过播放线：短暂保留 drawMusicBg 进入恢复态，重绘还原全部可见视图后 250ms 自动脱钩
            g_restoreGen.fetch_add(1, std::memory_order_acq_rel);
            g_restoreDetachScheduled.store(false, std::memory_order_release);
            g_cursorState.store(static_cast<uint8_t>(CursorThemeState::kRestoring), std::memory_order_release);
            HookRegistry::SetHookEnabled(g_drawMusicBgHook, true);
        }
    }

    void OnPostDisable(bool /*isProcessTerminating*/) override {
        g_cursorSpriteSetColorFn = nullptr;
        g_rawUpdateCursorFn = nullptr;
        g_cursorColorReadSafe.store(false, std::memory_order_release);
        g_cursorState.store(static_cast<uint8_t>(CursorThemeState::kNative), std::memory_order_release);
        g_restoreDetachScheduled.store(false, std::memory_order_release);
    }
};

} // namespace

} // namespace somf::mods::light_piano_roll

SOMF_REGISTER_MOD(somf::mods::light_piano_roll::LightPianoRollMod)
