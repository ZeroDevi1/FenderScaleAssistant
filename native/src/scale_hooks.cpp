#include "scale_hooks.h"

#include "host_offsets.h"
#include "inline_hook.h"
#include "state_sync.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>
#include <windows.h>

namespace fsa {

namespace {

struct RectI32 {
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;
};
static_assert(sizeof(RectI32) == 16, "RectI32 must be 16 bytes");

struct CclString {
    void* buf = nullptr;
    const void* ptr = nullptr;
};
static_assert(sizeof(CclString) == 16, "CclString must be 16 bytes");

struct KeyLabelArgs {
    int32_t midiPitch = 0;
    int32_t padding04 = 0;
    const CclString* text = nullptr;
    const RectI32* keyRect = nullptr;
    const void* font = nullptr;
    uint8_t invertColor = 0;
    uint8_t rightAlign = 1;
    uint8_t padding22[6] = {};
};
static_assert(sizeof(KeyLabelArgs) == 0x28, "KeyLabelArgs layout check");

struct NoteColorResult {
    uint32_t velocityFillColor = 0;
    uint32_t bodyFillColor = 0;
    uint32_t borderColor = 0;
    uint32_t padding0C = 0;
    uint8_t* noteEventPtr = nullptr;
    uint8_t hideVelocityBar = 0;
};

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

using DrawKeyLabelFn = void (*)(
    void* keyboardRenderer,
    void* pitchScaleModel,
    void* graphics,
    const KeyLabelArgs* args);

using DegreeToStringFn = CclString* (*)(
    CclString* outStr,
    int32_t degreeZeroBased);

using DrawMusicTimeLineFn = void (*)(
    void* musicTimeLine,
    void* drawContext);

using ComputeNoteColorsFn = bool (*)(
    void* musicEventRenderer,
    NoteColorResult* out,
    const void* noteDrawInfo,
    const void* palette,
    uint32_t flags);

using EditorChordsUpdateFn = void (*)(void* editorChords);

using PlugInEditorCreateViewFn = void* (*)(void* thisPlus88, void* arg2, void* arg3, void* arg4);
using DeviceEditorManagerRestoreFn = bool (*)(void* manager, void* archive);
using DeviceEditorManagerFollowFn = void (*)(void* manager, void* trackOrMsg);

using CclGuiSetPinnedFn = void (*)(void* popupFrame, bool pinned);
using CclGuiFindDetachedFrameFn = void* (*)(void* windowObj);
using CclGuiGetActiveWindowFn = void* (*)(void* windowManager);

constexpr UINT kMsgDeferredAutoPin = WM_APP + 0x22;
constexpr UINT_PTR kTimerDeferredAutoPin = 0x51A1;
constexpr UINT_PTR kTimerDeferredAutoPinRetry = 0x51A2;

using UpdateCursorColorFn = void (*)(void* timeLineView);
using CursorSpriteSetColorFn = void (*)(void* cursorSprite, const uint32_t* abgrColor);

using TransportParamChangedFn = void (*)(
    void* observer,
    void* param);

struct TimePosition {
    void* timeScale = nullptr;
    int32_t format = 0;
    int32_t padding = 0;
    double value = 0.0;
};
static_assert(sizeof(TimePosition) == 24, "TimePosition must be 24 bytes");

InlineHook g_drawGridHook;
InlineHook g_drawKeyboardHook;
InlineHook g_drawMusicBgHook;
InlineHook g_drawVertGridHook;
InlineHook g_computeNoteColorsHook;
InlineHook g_editorChordsUpdateHook;
InlineHook g_plugInEditorCreateViewHook;
InlineHook g_deviceMgrRestoreHook;
InlineHook g_deviceMgrFollowHook;
InlineHook g_updateCursorColorHook;
InlineHook g_transportParamChangedHook;
CursorSpriteSetColorFn g_cursorSpriteSetColorFn = nullptr;
DrawKeyLabelFn g_drawKeyLabelFn = nullptr;
DegreeToStringFn g_degreeToStringFn = nullptr;
CclGuiSetPinnedFn g_cclGuiSetPinnedFn = nullptr;
CclGuiFindDetachedFrameFn g_cclGuiFindDetachedFrameFn = nullptr;
CclGuiGetActiveWindowFn g_cclGuiGetActiveWindowFn = nullptr;
void* g_cclGuiWindowManager = nullptr;
bool g_autoPinAvailable = false;
HWND g_hostDispatchHwnd = nullptr;
std::atomic<uintptr_t> g_musicTimeLineVtable{0};
std::atomic<uintptr_t> g_musicEventRendererVtable{0};
std::atomic<uintptr_t> g_nonMusicEventRendererVtable{0};
// 打包实时和弦轨推导音阶：bit28=valid, bits16..19=root(0..11), bits0..11=mask
std::atomic<uint32_t> g_packedChordScale{0};
std::atomic<bool> g_darkCursorApplied{false};
std::atomic<bool> g_hooksActive{false};
std::atomic<int> g_activeDetourCalls{0};
std::atomic<int> g_autoPinLogBudget{8};
std::atomic<int> g_autoPinResultLogBudget{16};

// 琴键音级字符串缓存（UI 线程懒加载，消除每帧 40~80 次 ccltext 堆分配，卸载时释放）
CclString g_romanDegreeCache[12] = {};
CclString g_arabicDegreeCache[12] = {};
bool g_degreeCacheReady = false;
uint64_t g_lastChordTextHash = 0;

thread_local bool g_inRestoreDeviceEditors = false;
thread_local bool g_inFollowTrackSwitch = false;
thread_local bool g_inAutoPinExec = false;

constexpr uint16_t kMaskMajor =
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11);
constexpr uint16_t kMaskNaturalMinor =
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10);
constexpr uint16_t kMaskMelodicMinor =
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 11);
constexpr uint16_t kMaskDorian =
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10);
constexpr uint16_t kMaskLydian =
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) | (1u << 7) | (1u << 9) | (1u << 11);
constexpr uint16_t kMaskMixolydian =
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10);
constexpr uint16_t kMaskLocrian =
    (1u << 0) | (1u << 1) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 8) | (1u << 10);
constexpr uint16_t kMaskWholeTone =
    (1u << 0) | (1u << 2) | (1u << 4) | (1u << 6) | (1u << 8) | (1u << 10);
constexpr uint16_t kMaskDiminishedWH =
    (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 6) | (1u << 8) | (1u << 9) | (1u << 11);
constexpr uint16_t kMaskPhrygDom =
    (1u << 0) | (1u << 1) | (1u << 4) | (1u << 5) | (1u << 7) | (1u << 8) | (1u << 10);
constexpr uint16_t kMaskAltered =
    (1u << 0) | (1u << 1) | (1u << 3) | (1u << 4) | (1u << 6) | (1u << 8) | (1u << 10);

constexpr bool kIsBlackKey[12] = {
    false, true, false, true, false, false, true, false, true, false, true, false
};

struct EffectiveScale {
    int32_t root = 0;
    uint16_t mask = kMaskMajor;
    bool overridden = false;
    bool valid = false;
};

int NormalizePitchClass(int v) noexcept {
    int r = v % 12;
    return (r < 0) ? (r + 12) : r;
}

uint32_t PackChordScale(int32_t root, uint16_t mask) noexcept {
    return 0x10000000u | (static_cast<uint32_t>(NormalizePitchClass(root)) << 16) |
           static_cast<uint32_t>(mask & 0x0FFFu);
}

// 零堆分配 ASCII 不区分大小写子串匹配
bool ContainsAsciiIgnoreCase(const char* haystack, const char* needle) noexcept {
    if (!haystack || !needle || !*needle) {
        return false;
    }
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            const char a = (p[i] >= 'A' && p[i] <= 'Z') ? static_cast<char>(p[i] + 32) : p[i];
            const char b = (needle[i] >= 'A' && needle[i] <= 'Z') ? static_cast<char>(needle[i] + 32) : needle[i];
            if (a != b) break;
            ++i;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

// 零堆分配解析 Studio Pro 和弦轨显示文本（自动剥离 <sup> 等富文本标签，兼容 ♯/♭/ø/°/Δ 与转位斜杠）
bool ParseChordSymbolToScale(const wchar_t* raw, int32_t& outRoot, uint16_t& outMask) noexcept {
    if (!raw || !*raw) {
        return false;
    }
    char clean[128] = {};
    size_t cleanLen = 0;
    auto pushChar = [&](char c) noexcept {
        if (cleanLen + 1 < sizeof(clean)) {
            clean[cleanLen++] = c;
        }
    };
    auto pushLit = [&](const char* s) noexcept {
        while (*s && cleanLen + 1 < sizeof(clean)) {
            clean[cleanLen++] = *s++;
        }
    };

    bool inTag = false;
    for (const wchar_t* p = raw; *p; ++p) {
        const wchar_t wc = *p;
        if (wc == L'<') {
            inTag = true;
            continue;
        }
        if (wc == L'>') {
            inTag = false;
            continue;
        }
        if (inTag) {
            continue;
        }
        if (wc == 0x266F) { // ♯
            pushChar('#');
        } else if (wc == 0x266D) { // ♭
            pushChar('b');
        } else if (wc == 0x00F8 || wc == 0x00D8) { // ø / Ø
            pushLit("m7b5");
        } else if (wc == 0x00B0) { // °
            pushLit("dim");
        } else if (wc == 0x0394 || wc == 0x25B3) { // Δ / △
            pushLit("maj7");
        } else if (wc >= 0x20 && wc < 0x7F) {
            pushChar(static_cast<char>(wc));
        }
    }
    clean[cleanLen] = '\0';

    size_t pos = 0;
    while (pos < cleanLen && (clean[pos] == ' ' || clean[pos] == '\t')) {
        ++pos;
    }
    if (pos >= cleanLen) {
        return false;
    }

    int root = -1;
    switch (clean[pos]) {
    case 'C': case 'c': root = 0; break;
    case 'D': case 'd': root = 2; break;
    case 'E': case 'e': root = 4; break;
    case 'F': case 'f': root = 5; break;
    case 'G': case 'g': root = 7; break;
    case 'A': case 'a': root = 9; break;
    case 'B': case 'b': root = 11; break;
    default: return false;
    }
    ++pos;

    while (pos < cleanLen) {
        if (clean[pos] == '#') {
            root = NormalizePitchClass(root + 1);
            ++pos;
        } else if (clean[pos] == 'b') {
            root = NormalizePitchClass(root - 1);
            ++pos;
        } else {
            break;
        }
    }

    char qual[64] = {};
    size_t qualLen = 0;
    for (size_t i = pos; i < cleanLen && qualLen + 1 < sizeof(qual); ++i) {
        char c = clean[i];
        if (c == '/' || c == ' ' || c == '\t') {
            break;
        }
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        qual[qualLen++] = c;
    }
    qual[qualLen] = '\0';

    auto has = [&](const char* sub) noexcept { return std::strstr(qual, sub) != nullptr; };
    auto eq = [&](const char* s) noexcept { return std::strcmp(qual, s) == 0; };

    uint16_t mask = kMaskMajor;
    if (qualLen == 0 || eq("5") || eq("sus2") || eq("6") || eq("69") ||
        eq("6/9") || eq("add9") || eq("add2") || eq("add11")) {
        mask = kMaskMajor;
    } else if (has("m7b5") || has("min7b5") || has("-7b5") || has("m7-5")) {
        mask = kMaskLocrian;
    } else if (has("dim")) {
        mask = kMaskDiminishedWH;
    } else if (has("aug") || has("+")) {
        mask = kMaskWholeTone;
    } else if (has("mmaj") || has("minmaj") || has("m(maj") || has("-maj")) {
        mask = kMaskMelodicMinor;
    } else if ((qual[0] == 'm' && std::strncmp(qual, "maj", 3) != 0) || qual[0] == '-') {
        mask = (has("6") || has("13")) ? kMaskDorian : kMaskNaturalMinor;
    } else if (has("maj") && has("#11")) {
        mask = kMaskLydian;
    } else if (has("maj")) {
        mask = kMaskMajor;
    } else if (has("alt") || has("#9")) {
        mask = kMaskAltered;
    } else if (has("b9") || has("b13")) {
        mask = kMaskPhrygDom;
    } else if (has("7") || has("9") || has("11") || has("13") || has("sus")) {
        mask = kMaskMixolydian;
    }

    outRoot = root;
    outMask = mask;
    return true;
}

EffectiveScale ResolveEffectiveScaleFromState(void* pitchScaleModel, const StateSync::RenderState& rs) noexcept {
    EffectiveScale result;
    if (rs.scaleSource == 1) {
        result.root = NormalizePitchClass(rs.customRoot);
        result.mask = rs.customScaleMask;
        result.overridden = true;
        result.valid = (result.mask != 0);
        return result;
    }
    if (rs.scaleSource == 2) {
        const uint32_t packed = g_packedChordScale.load(std::memory_order_relaxed);
        if ((packed & 0x10000000u) != 0) {
            result.root = static_cast<int32_t>((packed >> 16) & 0xFu);
            result.mask = static_cast<uint16_t>(packed & 0x0FFFu);
            result.overridden = true;
            result.valid = (result.mask != 0);
            return result;
        }
    }

    if (!pitchScaleModel) {
        return result;
    }
    const auto* scaleObj = *reinterpret_cast<const uint8_t* const*>(
        static_cast<const uint8_t*>(pitchScaleModel) + kPitchScaleModelScaleOffset);
    if (!scaleObj) {
        return result;
    }
    int32_t hostRoot = 0;
    uint16_t hostMask = 0;
    std::memcpy(&hostRoot, scaleObj + kScaleRootNoteOffset, sizeof(hostRoot));
    std::memcpy(&hostMask, scaleObj + kScaleMaskOffset, sizeof(hostMask));
    if (hostMask == 0) {
        return result;
    }
    result.root = NormalizePitchClass(hostRoot);
    result.mask = hostMask;
    result.overridden = false;
    result.valid = true;
    return result;
}

EffectiveScale ResolveEffectiveScale(void* pitchScaleModel) noexcept {
    return ResolveEffectiveScaleFromState(pitchScaleModel, StateSync::GetRenderState());
}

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
thread_local int g_activeLightDrawTheme = 0;
thread_local bool g_inTempoRelocate = false;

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

// 构造浅色钢琴卷帘调色板（1=Cubase浅灰, 2=护眼暖灰, 3=高对比浅色；保留宿主原线宽与计数）
void ApplyLightThemeColors(uint8_t* palette, int theme, LightPaletteKind kind) noexcept {
    uint32_t blackRow = MakeAbgr(220, 220, 220); // #DCDCDC 黑键 / 调外行
    uint32_t whiteRow = MakeAbgr(242, 242, 242); // #F2F2F2 白键 / 调内行（明亮清透不灰暗）
    uint32_t gridNormal = MakeAbgr(0, 0, 0, 0x1A); // 细分量化线：轻盈通透不压暗底色
    uint32_t gridBeat = MakeAbgr(0, 0, 0, 0x42);   // 拍线：清晰中灰
    uint32_t gridBar = MakeAbgr(0, 0, 0, 0x96);    // 小节线：清晰炭灰，一眼定位小节边界

    if (theme == 2) {
        // 护眼暖灰（明亮柔和的纸面质感）
        blackRow = MakeAbgr(219, 213, 200); // #DBD5C8
        whiteRow = MakeAbgr(239, 235, 226); // #EFEBE2
        gridNormal = MakeAbgr(0, 0, 0, 0x18);
        gridBeat = MakeAbgr(0, 0, 0, 0x3C);
        gridBar = MakeAbgr(0, 0, 0, 0x8A);
    } else if (theme == 3) {
        // 高对比浅色（最高亮度与最锐利小节/行对比）
        blackRow = MakeAbgr(214, 214, 214); // #D6D6D6
        whiteRow = MakeAbgr(247, 247, 247); // #F7F7F7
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
    // drawGrid 对该基色分别减去 ~4（普通音高线）和 ~11（八度/主音分隔线）
    switch (kind) {
    case LightPaletteKind::kActive:
        if (theme == 2) {
            return MakeAbgr(200, 195, 185);
        }
        if (theme == 3) {
            return MakeAbgr(198, 198, 198);
        }
        return MakeAbgr(204, 204, 204); // 普通线 #C8C8C8，八度/主音线 #C0C0C0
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
        if (!musicTimeLine || !drawContext || theme <= 0) {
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

struct ActiveCallGuard {
    ActiveCallGuard() noexcept { g_activeDetourCalls.fetch_add(1, std::memory_order_acquire); }
    ~ActiveCallGuard() noexcept { g_activeDetourCalls.fetch_sub(1, std::memory_order_release); }
};

// 仅在同步绘制期间将 PitchScaleModel->scaleObj 替换为栈上影子拷贝，
// 不修改宿主原始 MusicalScale 对象，保证音符输入、拖拽与音频线程始终保持原生行为。
class ScopedShadowScale {
public:
    ScopedShadowScale(void* pitchScaleModel, bool forceSnapVisual) noexcept {
        if (!pitchScaleModel) {
            return;
        }
        auto** slot = reinterpret_cast<uint8_t**>(
            static_cast<uint8_t*>(pitchScaleModel) + kPitchScaleModelScaleOffset);
        uint8_t* orig = *slot;
        if (!orig) {
            return;
        }
        // 已处于 In Scale 折叠模式时不干预
        if (orig[kScaleInScaleOnlyOffset] != 0) {
            return;
        }

        const EffectiveScale eff = ResolveEffectiveScale(pitchScaleModel);
        const bool needSnap = forceSnapVisual && (orig[kScaleSnapOffset] == 0);
        const bool needOverride = eff.overridden && eff.valid;
        if (!needSnap && !needOverride) {
            return;
        }

        std::memcpy(shadow_, orig, kScaleShadowCopySize);
        if (needOverride) {
            std::memcpy(shadow_ + kScaleRootNoteOffset, &eff.root, sizeof(eff.root));
            std::memcpy(shadow_ + kScaleMaskOffset, &eff.mask, sizeof(eff.mask));
        }
        if (needSnap) {
            shadow_[kScaleSnapOffset] = 1;
        }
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
    if (g_activeLightDrawKind != LightPaletteKind::kNone && g_activeLightDrawTheme > 0) {
        effectiveLineBase = LightHorizontalLineBaseColor(g_activeLightDrawTheme, g_activeLightDrawKind);
    }

    ScopedShadowScale shadow(pitchScaleModel, StateSync::IsFollowScaleEnabled());
    origFn(pitchScaleModel, graphics, clipRect, bgColor, effectiveLineBase, arg6, arg7);
}

template <typename Fn>
Fn GetVtableMethod(void* obj, size_t offset) noexcept {
    auto* vtable = *reinterpret_cast<uint8_t* const*>(obj);
    return *reinterpret_cast<Fn const*>(vtable + offset);
}

bool IsMusicTimeLineObject(void* obj) noexcept {
    const uintptr_t expectedVtable = g_musicTimeLineVtable.load(std::memory_order_acquire);
    return obj && expectedVtable != 0 &&
           *reinterpret_cast<const uintptr_t*>(obj) == expectedVtable;
}

bool IsTimeLineRecording(void* timeLineView) noexcept {
    if (!timeLineView) {
        return false;
    }
    void* hostCtx = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(timeLineView) + kTimeLineViewHostContextOffset);
    if (!hostCtx) {
        return false;
    }
    void* recorder = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(hostCtx) + kHostContextRecorderOffset);
    if (!recorder) {
        return false;
    }
    using IsRecordingFn = bool (*)(void*);
    return GetVtableMethod<IsRecordingFn>(recorder, kRecorderIsRecordingVtableOffset)(recorder);
}

void ApplyDarkPlayheadCursorIfNeeded(void* musicTimeLine) noexcept {
    if (!musicTimeLine || !g_cursorSpriteSetColorFn || IsTimeLineRecording(musicTimeLine)) {
        return;
    }
    void* cursorSprite = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(musicTimeLine) + kTimeLineViewCursorSpriteOffset);
    if (!cursorSprite) {
        return;
    }
    // 浅色背景配高对比深炭黑播放线（#14181E），与深色背景的浅白播放线形成对等可视度
    const uint32_t darkCursorColor = MakeAbgr(20, 24, 30);
    g_cursorSpriteSetColorFn(cursorSprite, &darkCursorColor);
    g_darkCursorApplied.store(true, std::memory_order_relaxed);
}

void DetourDrawMusicBackground(void* musicTimeLine, void* drawContext) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DrawMusicTimeLineFn>(g_drawMusicBgHook.Trampoline());
    if (!origFn) {
        return;
    }

    // 0x10BC280 仅由 MusicTimeLine 使用，运行时直接记录其真实 vtable 供垂直网格与播放线 Hook 精确过滤
    if (musicTimeLine) {
        const uintptr_t observed = *reinterpret_cast<const uintptr_t*>(musicTimeLine);
        if (observed != 0 && g_musicTimeLineVtable.load(std::memory_order_relaxed) != observed) {
            g_musicTimeLineVtable.store(observed, std::memory_order_release);
        }
    }

    const int theme = StateSync::GetPianoRollTheme();
    if (theme > 0) {
        ApplyDarkPlayheadCursorIfNeeded(musicTimeLine);
        ScopedLightPalette lightPalette(musicTimeLine, drawContext, theme, true);
        origFn(musicTimeLine, drawContext);
    } else {
        if (g_darkCursorApplied.exchange(false, std::memory_order_relaxed)) {
            if (auto* origUpdateCursor =
                    reinterpret_cast<UpdateCursorColorFn>(g_updateCursorColorHook.Trampoline())) {
                origUpdateCursor(musicTimeLine);
            }
        }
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
    const int theme = StateSync::GetPianoRollTheme();
    if (theme > 0 && IsMusicTimeLineObject(timeLineView)) {
        ScopedLightPalette lightPalette(timeLineView, drawContext, theme, false);
        origFn(timeLineView, drawContext);
    } else {
        origFn(timeLineView, drawContext);
    }
}

void DetourUpdateCursorColor(void* timeLineView) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<UpdateCursorColorFn>(g_updateCursorColorHook.Trampoline());
    if (!origFn) {
        return;
    }

    origFn(timeLineView);
    if (StateSync::GetPianoRollTheme() > 0 && IsMusicTimeLineObject(timeLineView)) {
        ApplyDarkPlayheadCursorIfNeeded(timeLineView);
    }
}

void DetourTransportParamChanged(void* observer, void* param) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<TransportParamChangedFn>(g_transportParamChangedHook.Trampoline());
    if (!origFn) {
        return;
    }

    if (g_inTempoRelocate || !StateSync::IsLockPlayheadBarOnTempoEnabled() || !observer || !param) {
        origFn(observer, param);
        return;
    }

    using GetTagFn = uint32_t (*)(void*);
    const uint32_t tag = GetVtableMethod<GetTagFn>(param, kParamGetTagVtableOffset)(param);
    if (tag != kParamTagTempo && tag != kParamTagTapTempo) {
        origFn(observer, param);
        return;
    }

    void* transport = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(observer) + kTransportObserverTransportOffset);
    if (!transport) {
        origFn(observer, param);
        return;
    }

    using IsPlayingFn = bool (*)(void*);
    using GetTimeScaleFn = void* (*)(void*);
    using GetPositionFn = void (*)(void*, TimePosition*);
    using LocateFn = void (*)(void*, const TimePosition*);
    using RefOpFn = void (*)(void*);

    auto isPlayingFn = GetVtableMethod<IsPlayingFn>(transport, kTransportIsPlayingVtableOffset);
    if (isPlayingFn(transport)) {
        // 播放中不强行重定位，避免音频引擎跳音
        origFn(observer, param);
        return;
    }

    void* timeScale = GetVtableMethod<GetTimeScaleFn>(transport, kTransportGetTimeScaleVtableOffset)(transport);
    if (!timeScale) {
        origFn(observer, param);
        return;
    }

    TimePosition savedMusicalPos{};
    savedMusicalPos.timeScale = timeScale;
    savedMusicalPos.format = kTimeFormatMusical;
    savedMusicalPos.value = 0.0;
    GetVtableMethod<RefOpFn>(timeScale, kComAddRefVtableOffset)(timeScale);

    GetVtableMethod<GetPositionFn>(transport, kTransportGetPositionVtableOffset)(transport, &savedMusicalPos);

    g_inTempoRelocate = true;
    origFn(observer, param);
    if (!isPlayingFn(transport)) {
        GetVtableMethod<LocateFn>(transport, kTransportLocateVtableOffset)(transport, &savedMusicalPos);
    }
    g_inTempoRelocate = false;

    if (savedMusicalPos.timeScale) {
        GetVtableMethod<RefOpFn>(savedMusicalPos.timeScale, kComReleaseVtableOffset)(savedMusicalPos.timeScale);
    }
}

uint32_t ReplaceRgbPreserveAlpha(uint32_t origAbgr, uint8_t r, uint8_t g, uint8_t b) noexcept {
    const uint8_t a = static_cast<uint8_t>((origAbgr >> 24) & 0xFFu);
    return MakeAbgr(r, g, b, a);
}

bool DetourComputeNoteColors(
    void* musicEventRenderer,
    NoteColorResult* out,
    const void* noteDrawInfo,
    const void* palette,
    uint32_t flags) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<ComputeNoteColorsFn>(g_computeNoteColorsHook.Trampoline());
    if (!origFn) {
        return false;
    }

    const bool ok = origFn(musicEventRenderer, out, noteDrawInfo, palette, flags);
    const StateSync::RenderState rs = StateSync::GetRenderState();
    if (!ok || !rs.outOfScaleAlert || !musicEventRenderer || !out || !out->noteEventPtr) {
        return ok;
    }

    // 严格限定钢琴卷帘音符渲染器（动态识别 CCL ClassInfo == "MusicEventTheme"，不对鼓编辑器菱形打击点着色）
    const uintptr_t observedVtable = *reinterpret_cast<const uintptr_t*>(musicEventRenderer);
    if (observedVtable == 0) {
        return ok;
    }
    const uintptr_t expectedVtable = g_musicEventRendererVtable.load(std::memory_order_relaxed);
    if (observedVtable != expectedVtable) {
        if (observedVtable == g_nonMusicEventRendererVtable.load(std::memory_order_relaxed)) {
            return ok;
        }
        using GetClassInfoFn = const uint8_t* (*)(void*);
        bool isMusicEventTheme = false;
        const uint8_t* ci = GetVtableMethod<GetClassInfoFn>(musicEventRenderer, kObjectGetClassInfoVtableOffset)(musicEventRenderer);
        for (int depth = 0; ci && depth < 12; ++depth) {
            const char* cname = *reinterpret_cast<const char* const*>(ci + kClassInfoNameOffset);
            if (cname && std::strcmp(cname, "MusicEventTheme") == 0) {
                isMusicEventTheme = true;
                break;
            }
            ci = *reinterpret_cast<const uint8_t* const*>(ci + kClassInfoParentOffset);
        }
        if (isMusicEventTheme) {
            g_musicEventRendererVtable.store(observedVtable, std::memory_order_relaxed);
        } else {
            g_nonMusicEventRendererVtable.store(observedVtable, std::memory_order_relaxed);
            return ok;
        }
    }

    void* pitchScaleModel = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(musicEventRenderer) + kMusicEventRendererScaleModelOffset);
    const EffectiveScale eff = ResolveEffectiveScaleFromState(pitchScaleModel, rs);
    if (!eff.valid) {
        return ok;
    }

    int32_t midiPitch = 0;
    std::memcpy(&midiPitch, out->noteEventPtr + kNoteEventPitchOffset, sizeof(midiPitch));
    const int pc = NormalizePitchClass(midiPitch);
    const int interval = NormalizePitchClass(pc - eff.root);
    if ((eff.mask & static_cast<uint16_t>(1u << interval)) != 0) {
        return ok;
    }

    uint32_t noteFlags = 0;
    std::memcpy(&noteFlags, out->noteEventPtr + kNoteEventFlagsOffset, sizeof(noteFlags));
    const bool isMuted = (noteFlags & kNoteFlagMuted) != 0;
    const bool isSelected = (noteFlags & kNoteFlagSelected) != 0;
    const bool isLight = rs.pianoRollTheme > 0;

    if (isMuted) {
        out->bodyFillColor = ReplaceRgbPreserveAlpha(out->bodyFillColor, 148, 108, 112);
        out->velocityFillColor = ReplaceRgbPreserveAlpha(out->velocityFillColor, 166, 112, 116);
        out->borderColor = ReplaceRgbPreserveAlpha(out->borderColor, 108, 64, 68);
    } else if (isSelected) {
        out->bodyFillColor = ReplaceRgbPreserveAlpha(out->bodyFillColor, 245, 112, 92);
        out->velocityFillColor = ReplaceRgbPreserveAlpha(out->velocityFillColor, 255, 76, 58);
        out->borderColor = isLight
            ? ReplaceRgbPreserveAlpha(out->borderColor, 128, 18, 22)
            : ReplaceRgbPreserveAlpha(out->borderColor, 255, 232, 184);
    } else if (isLight) {
        out->bodyFillColor = ReplaceRgbPreserveAlpha(out->bodyFillColor, 214, 76, 84);
        out->velocityFillColor = ReplaceRgbPreserveAlpha(out->velocityFillColor, 234, 54, 64);
        out->borderColor = ReplaceRgbPreserveAlpha(out->borderColor, 126, 22, 30);
    } else {
        out->bodyFillColor = ReplaceRgbPreserveAlpha(out->bodyFillColor, 188, 56, 66);
        out->velocityFillColor = ReplaceRgbPreserveAlpha(out->velocityFillColor, 226, 62, 72);
        out->borderColor = ReplaceRgbPreserveAlpha(out->borderColor, 255, 136, 140);
    }

    return ok;
}

void DetourEditorChordsUpdate(void* editorChords) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<EditorChordsUpdateFn>(g_editorChordsUpdateHook.Trampoline());
    if (!origFn) {
        return;
    }

    origFn(editorChords);
    if (!editorChords) {
        return;
    }

    void* buf = *reinterpret_cast<void**>(
        static_cast<uint8_t*>(editorChords) + kEditorChordsCursorBufOffset);
    // ccltext.dll vtable+0xA8 返回 const wchar_t* const*（指向内部 UTF-16 指针字段）
    const auto* rawPtrSlot = *reinterpret_cast<const wchar_t* const* const*>(
        static_cast<uint8_t*>(editorChords) + kEditorChordsCursorPtrOffset);

    uint32_t nextPacked = 0;
    if (buf && rawPtrSlot && *rawPtrSlot) {
        using IsEmptyFn = bool (*)(void*);
        if (!GetVtableMethod<IsEmptyFn>(buf, kStringBufIsEmptyVtableOffset)(buf)) {
            const wchar_t* rawStr = *rawPtrSlot;
            uint64_t hash = 14695981039346656037ull;
            for (const wchar_t* p = rawStr; *p; ++p) {
                hash ^= static_cast<uint64_t>(*p);
                hash *= 1099511628211ull;
            }
            if (hash == g_lastChordTextHash && g_packedChordScale.load(std::memory_order_relaxed) != 0) {
                return;
            }
            g_lastChordTextHash = hash;
            int32_t chordRoot = 0;
            uint16_t chordMask = kMaskMajor;
            if (ParseChordSymbolToScale(rawStr, chordRoot, chordMask)) {
                nextPacked = PackChordScale(chordRoot, chordMask);
            }
        } else {
            g_lastChordTextHash = 0;
        }
    } else {
        g_lastChordTextHash = 0;
    }

    const uint32_t prevPacked = g_packedChordScale.exchange(nextPacked, std::memory_order_relaxed);
    if (prevPacked != nextPacked && StateSync::GetScaleSource() == 2) {
        StateSync::RequestHostRepaint();
    }
}

struct ScopedThreadFlag {
    bool& flag;
    bool prev;
    explicit ScopedThreadFlag(bool& f) noexcept : flag(f), prev(f) { flag = true; }
    ~ScopedThreadFlag() noexcept { flag = prev; }
};

enum class PluginEditorKind : uint8_t {
    kUnknown = 0,
    kInstrument,
    kEffect,
};

// 零堆分配沿 CCL ClassInfo 继承链识别插件编辑器类型（乐器 vs 效果器）
PluginEditorKind ClassifyPluginEditor(void* editor, std::string* outNames = nullptr) noexcept {
    if (!editor) {
        return PluginEditorKind::kUnknown;
    }
    using GetClassInfoFn = const uint8_t* (*)(void*);
    const uint8_t* ci = GetVtableMethod<GetClassInfoFn>(editor, kObjectGetClassInfoVtableOffset)(editor);
    PluginEditorKind found = PluginEditorKind::kUnknown;
    for (int depth = 0; ci && depth < 12; ++depth) {
        const auto* name = *reinterpret_cast<const char* const*>(ci + kClassInfoNameOffset);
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
        ci = *reinterpret_cast<const uint8_t* const*>(ci + kClassInfoParentOffset);
    }
    return found;
}

bool IsCclObjectOfClass(void* obj, const char* targetClassName) noexcept {
    if (!obj || !targetClassName) {
        return false;
    }
    using GetClassInfoFn = const uint8_t* (*)(void*);
    const uint8_t* ci = GetVtableMethod<GetClassInfoFn>(obj, kObjectGetClassInfoVtableOffset)(obj);
    for (int depth = 0; ci && depth < 12; ++depth) {
        const char* name = *reinterpret_cast<const char* const*>(ci + kClassInfoNameOffset);
        if (name && std::strcmp(name, targetClassName) == 0) {
            return true;
        }
        ci = *reinterpret_cast<const uint8_t* const*>(ci + kClassInfoParentOffset);
    }
    return false;
}

bool TryPinPopupFrame(void* popupFrame, const char** outReason = nullptr) noexcept {
    if (!popupFrame || !g_cclGuiSetPinnedFn) {
        if (outReason) *outReason = "null-arg";
        return false;
    }
    if (!IsCclObjectOfClass(popupFrame, "PopupFrameItem")) {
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
    g_cclGuiSetPinnedFn(popupFrame, true);
    if (outReason) *outReason = "pinned";
    return true;
}

bool TryAutoPinActiveWindow() noexcept {
    if (!g_autoPinAvailable || g_inAutoPinExec || !g_cclGuiGetActiveWindowFn ||
        !g_cclGuiFindDetachedFrameFn || !g_cclGuiWindowManager) {
        return false;
    }
    void* activeWin = g_cclGuiGetActiveWindowFn(g_cclGuiWindowManager);
    if (!activeWin) {
        if (StateSync::IsFileLoggingEnabled() && g_autoPinResultLogBudget.load(std::memory_order_relaxed) > 0) {
            g_autoPinResultLogBudget.fetch_sub(1, std::memory_order_relaxed);
            StateSync::Log("AutoPin check: activeWin=null.");
        }
        return false;
    }
    void* popupFrame = g_cclGuiFindDetachedFrameFn(activeWin);
    if (!popupFrame) {
        if (StateSync::IsFileLoggingEnabled() && g_autoPinResultLogBudget.load(std::memory_order_relaxed) > 0) {
            g_autoPinResultLogBudget.fetch_sub(1, std::memory_order_relaxed);
            StateSync::Log("AutoPin check: detached popupFrame=null.");
        }
        return false;
    }
    const char* reason = "unknown";
    const bool ok = TryPinPopupFrame(popupFrame, &reason);
    if (StateSync::IsFileLoggingEnabled() && g_autoPinResultLogBudget.load(std::memory_order_relaxed) > 0) {
        g_autoPinResultLogBudget.fetch_sub(1, std::memory_order_relaxed);
        StateSync::LogFormat("AutoPin check: result=%s (%s).", ok ? "ok" : "skip", reason);
    }
    return ok;
}

LRESULT CALLBACK HostDispatchWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kMsgDeferredAutoPin) {
        KillTimer(hwnd, kTimerDeferredAutoPin);
        KillTimer(hwnd, kTimerDeferredAutoPinRetry);
        SetTimer(hwnd, kTimerDeferredAutoPin, 60, nullptr);
        return 0;
    }
    if (msg == WM_TIMER && wParam == kTimerDeferredAutoPin) {
        KillTimer(hwnd, kTimerDeferredAutoPin);
        if (StateSync::GetAutoPinMode() > 0 && !g_inRestoreDeviceEditors && !g_inFollowTrackSwitch) {
            if (!TryAutoPinActiveWindow()) {
                // 重型第三方 VST3（如 Pianoteq / Ample Guitar）窗口可能晚于 createEditorView 激活，追加一次补检
                SetTimer(hwnd, kTimerDeferredAutoPinRetry, 180, nullptr);
            }
        }
        return 0;
    }
    if (msg == WM_TIMER && wParam == kTimerDeferredAutoPinRetry) {
        KillTimer(hwnd, kTimerDeferredAutoPinRetry);
        if (StateSync::GetAutoPinMode() > 0 && !g_inRestoreDeviceEditors && !g_inFollowTrackSwitch) {
            TryAutoPinActiveWindow();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void CreateHostDispatchWindow() {
    if (g_hostDispatchHwnd) {
        return;
    }
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &HostDispatchWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"FsaHostDispatchWindow";
    RegisterClassExW(&wc);
    g_hostDispatchHwnd = CreateWindowExW(
        0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInst, nullptr);
}

void DestroyHostDispatchWindow() {
    if (g_hostDispatchHwnd) {
        DestroyWindow(g_hostDispatchHwnd);
        g_hostDispatchHwnd = nullptr;
    }
}

bool DetourDeviceEditorManagerRestore(void* manager, void* archive) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DeviceEditorManagerRestoreFn>(g_deviceMgrRestoreHook.Trampoline());
    if (!origFn) {
        return false;
    }
    ScopedThreadFlag guard(g_inRestoreDeviceEditors);
    return origFn(manager, archive);
}

void DetourDeviceEditorManagerFollow(void* manager, void* trackOrMsg) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<DeviceEditorManagerFollowFn>(g_deviceMgrFollowHook.Trampoline());
    if (!origFn) {
        return;
    }
    ScopedThreadFlag guard(g_inFollowTrackSwitch);
    origFn(manager, trackOrMsg);
}

void* DetourPlugInEditorCreateView(void* thisPlus88, void* arg2, void* arg3, void* arg4) {
    ActiveCallGuard callGuard;
    auto* origFn = reinterpret_cast<PlugInEditorCreateViewFn>(g_plugInEditorCreateViewHook.Trampoline());
    if (!origFn) {
        return nullptr;
    }

    void* view = origFn(thisPlus88, arg2, arg3, arg4);

    const int autoPinMode = StateSync::GetAutoPinMode();
    if (autoPinMode <= 0 || !g_autoPinAvailable || !thisPlus88 ||
        g_inRestoreDeviceEditors || g_inFollowTrackSwitch || g_inAutoPinExec) {
        return view;
    }

    auto* ctrl = static_cast<uint8_t*>(thisPlus88) - kPlugInEditorThisAdjust;
    void* device = *reinterpret_cast<void**>(ctrl + kPlugInEditorDeviceOffset);

    const bool wantLog = StateSync::IsFileLoggingEnabled() && (g_autoPinLogBudget.load(std::memory_order_relaxed) > 0);
    bool shouldPin = (autoPinMode == 2);
    if (!shouldPin || wantLog) {
        std::string classChain;
        const PluginEditorKind kind = ClassifyPluginEditor(device, wantLog ? &classChain : nullptr);
        if (wantLog && g_autoPinLogBudget.fetch_sub(1, std::memory_order_relaxed) > 0) {
            StateSync::LogFormat("AutoPin PlugInEditorCreateView mode=%d kind=%d classes=[%s]",
                                 autoPinMode, static_cast<int>(kind), classChain.c_str());
        }
        if (autoPinMode == 1 && kind == PluginEditorKind::kInstrument) {
            shouldPin = true;
        }
    }
    if (shouldPin && g_hostDispatchHwnd) {
        PostMessageW(g_hostDispatchHwnd, kMsgDeferredAutoPin, 0, 0);
    }

    return view;
}

class ScopedKeyboardFontSize {
public:
    ScopedKeyboardFontSize(void* keyboardRenderer, float newSize) noexcept {
        if (!keyboardRenderer || newSize <= 0.0f) {
            return;
        }
        sizePtr_ = reinterpret_cast<float*>(
            static_cast<uint8_t*>(keyboardRenderer) + kKeyboardFontSizeOffset);
        origSize_ = *sizePtr_;
        *sizePtr_ = newSize;
        modified_ = true;
    }

    ~ScopedKeyboardFontSize() noexcept {
        if (modified_ && sizePtr_) {
            *sizePtr_ = origSize_;
        }
    }

    ScopedKeyboardFontSize(const ScopedKeyboardFontSize&) = delete;
    ScopedKeyboardFontSize& operator=(const ScopedKeyboardFontSize&) = delete;

private:
    float* sizePtr_ = nullptr;
    float origSize_ = 0.0f;
    bool modified_ = false;
};

void EnsureDegreeStringCache() noexcept {
    if (g_degreeCacheReady || !g_degreeToStringFn) {
        return;
    }
    using SetTextFn = void (*)(void*, uint32_t, const char*, int32_t);
    using GetPtrFn = const void* (*)(void*);
    for (int i = 0; i < 12; ++i) {
        g_degreeToStringFn(&g_romanDegreeCache[i], i);
        g_degreeToStringFn(&g_arabicDegreeCache[i], i);
        if (g_arabicDegreeCache[i].buf) {
            char numBuf[8] = {};
            std::snprintf(numBuf, sizeof(numBuf), "%d", i + 1);
            GetVtableMethod<SetTextFn>(g_arabicDegreeCache[i].buf, kStringBufSetTextVtableOffset)(
                g_arabicDegreeCache[i].buf, kStringEncodingAscii, numBuf, -1);
            g_arabicDegreeCache[i].ptr = GetVtableMethod<GetPtrFn>(
                g_arabicDegreeCache[i].buf, kStringBufGetPtrVtableOffset)(g_arabicDegreeCache[i].buf);
        }
    }
    g_degreeCacheReady = true;
}

void ReleaseDegreeStringCache() noexcept {
    if (!g_degreeCacheReady) {
        return;
    }
    using ReleaseFn = void (*)(void*);
    for (int i = 0; i < 12; ++i) {
        if (g_romanDegreeCache[i].buf) {
            GetVtableMethod<ReleaseFn>(g_romanDegreeCache[i].buf, kComReleaseVtableOffset)(g_romanDegreeCache[i].buf);
            g_romanDegreeCache[i] = {};
        }
        if (g_arabicDegreeCache[i].buf) {
            GetVtableMethod<ReleaseFn>(g_arabicDegreeCache[i].buf, kComReleaseVtableOffset)(g_arabicDegreeCache[i].buf);
            g_arabicDegreeCache[i] = {};
        }
    }
    g_degreeCacheReady = false;
}

void DrawPianoKeyDegrees(
    void* keyboardRenderer,
    void* pitchScaleModel,
    const void* bounds,
    void* graphics,
    const void* clipRect,
    const StateSync::RenderState& rs) noexcept {
    const int degreeMode = rs.scaleDegreeMode;
    if (degreeMode <= 0 || !keyboardRenderer || !pitchScaleModel || !bounds || !graphics || !clipRect ||
        !g_drawKeyLabelFn || !g_degreeToStringFn) {
        return;
    }

    int32_t viewMode = 0;
    int32_t orientation = 0;
    std::memcpy(&viewMode, static_cast<const uint8_t*>(keyboardRenderer) + kKeyboardViewModeOffset, sizeof(viewMode));
    std::memcpy(&orientation, static_cast<const uint8_t*>(pitchScaleModel) + kPitchScaleModelOrientationOffset, sizeof(orientation));
    if (viewMode != 0 || orientation != 0) {
        return;
    }

    double rowScale = 0.0;
    std::memcpy(&rowScale, static_cast<const uint8_t*>(pitchScaleModel) + kPitchScaleModelRowScaleOffset, sizeof(rowScale));
    if (rowScale <= 0.0) {
        return;
    }
    const double rowHeight = 1.0 / rowScale;
    if (rowHeight < 10.0) {
        return;
    }

    const EffectiveScale eff = ResolveEffectiveScaleFromState(pitchScaleModel, rs);
    if (!eff.valid) {
        return;
    }

    int degreeForPc[12] = {};
    int degCount = 0;
    for (int semi = 0; semi < 12; ++semi) {
        if ((eff.mask & static_cast<uint16_t>(1u << semi)) != 0) {
            ++degCount;
            degreeForPc[(eff.root + semi) % 12] = degCount;
        }
    }
    if (degCount == 0) {
        return;
    }

    EnsureDegreeStringCache();
    const CclString* labelTable = (degreeMode == 1) ? g_arabicDegreeCache : g_romanDegreeCache;

    float origFontSize = 10.0f;
    float minFontSize = 7.0f;
    std::memcpy(&origFontSize, static_cast<const uint8_t*>(keyboardRenderer) + kKeyboardFontSizeOffset, sizeof(origFontSize));
    std::memcpy(&minFontSize, static_cast<const uint8_t*>(keyboardRenderer) + kKeyboardMinFontSizeOffset, sizeof(minFontSize));

    const float whiteCapByRow = static_cast<float>(rowHeight * 0.86);
    const float blackCapByRow = static_cast<float>(rowHeight * 0.78);
    const float whiteFontSize = (std::max)(
        minFontSize,
        (std::min)(whiteCapByRow, (std::min)(15.5f, (std::max)(origFontSize * 1.40f, static_cast<float>(rowHeight * 0.66)))));
    const float blackFontSize = (std::max)(
        minFontSize,
        (std::min)(blackCapByRow, (std::min)(13.5f, (std::max)(origFontSize * 1.24f, static_cast<float>(rowHeight * 0.56)))));

    ScopedKeyboardFontSize fontSizeGuard(keyboardRenderer, whiteFontSize);
    auto* liveFontSizePtr = reinterpret_cast<float*>(
        static_cast<uint8_t*>(keyboardRenderer) + kKeyboardFontSizeOffset);

    RectI32 clip{};
    std::memcpy(&clip, clipRect, sizeof(clip));

    using GetCountFn = int32_t (*)(void*);
    using GetPitchAtFn = int32_t (*)(void*, int32_t);
    using GetKeyRectFn = void (*)(void*, RectI32*, int32_t, void*, const void*);

    auto getCount = GetVtableMethod<GetCountFn>(pitchScaleModel, kPitchScaleModelGetCountVtableOffset);
    auto getPitchAt = GetVtableMethod<GetPitchAtFn>(pitchScaleModel, kPitchScaleModelGetPitchAtVtableOffset);
    auto getKeyRect = GetVtableMethod<GetKeyRectFn>(keyboardRenderer, kKeyboardGetKeyRectVtableOffset);

    const int32_t count = getCount(pitchScaleModel);
    const void* fontPtr = static_cast<const uint8_t*>(keyboardRenderer) + kKeyboardFontOffset;

    for (int32_t i = 0; i < count; ++i) {
        const int32_t midiPitch = getPitchAt(pitchScaleModel, i);
        const int pc = NormalizePitchClass(midiPitch);
        const int deg = degreeForPc[pc];
        if (deg <= 0 || deg > 12) {
            continue;
        }
        const CclString& labelStr = labelTable[deg - 1];
        if (!labelStr.buf) {
            continue;
        }

        RectI32 keyRect{};
        getKeyRect(keyboardRenderer, &keyRect, midiPitch, pitchScaleModel, bounds);
        if (keyRect.right <= clip.left || keyRect.left >= clip.right ||
            keyRect.bottom <= clip.top || keyRect.top >= clip.bottom) {
            continue;
        }
        if (keyRect.bottom - keyRect.top < 9) {
            continue;
        }

        const bool isBlack = kIsBlackKey[pc];
        const int32_t keyW = keyRect.right - keyRect.left;
        const int32_t keyH = keyRect.bottom - keyRect.top;
        RectI32 labelRect = keyRect;
        uint8_t useRightAlign = 1;
        float drawFontSize = isBlack ? blackFontSize : whiteFontSize;

        if (!isBlack) {
            if (pc == 0) {
                const int32_t cRightReserve = (keyW >= 54) ? 28 : 22;
                labelRect.left = keyRect.left + 9;
                labelRect.right = keyRect.right - cRightReserve;
                labelRect.top = keyRect.top + (keyH * 46) / 100;
                useRightAlign = 0;
                const float lowerH = static_cast<float>(labelRect.bottom - labelRect.top);
                if (lowerH < 9.0f || labelRect.right - labelRect.left < 10) {
                    continue;
                }
                drawFontSize = (std::max)(minFontSize, (std::min)(whiteFontSize, lowerH * 0.88f));
            } else {
                const int32_t shift = (keyW >= 42) ? 12 : 7;
                labelRect.right -= shift;
            }
        } else {
            const int32_t shift = (keyW >= 30) ? 8 : 4;
            labelRect.right -= shift;
        }
        if (labelRect.right - labelRect.left < 10) {
            continue;
        }

        *liveFontSizePtr = drawFontSize;

        KeyLabelArgs args{};
        args.midiPitch = midiPitch;
        args.text = &labelStr;
        args.keyRect = &labelRect;
        args.font = fontPtr;
        args.invertColor = isBlack ? 1 : 0;
        args.rightAlign = useRightAlign;

        g_drawKeyLabelFn(keyboardRenderer, pitchScaleModel, graphics, &args);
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

    if (pitchScaleModel) {
        const StateSync::RenderState rs = StateSync::GetRenderState();
        ScopedRootMarkFlag rootMark(keyboardRenderer, rs.rootMark);
        ScopedShadowScale shadow(pitchScaleModel, rs.followScale);
        origFn(keyboardRenderer, pitchScaleModel, bounds, graphics, clipRect);
        if (rs.scaleDegreeMode > 0) {
            DrawPianoKeyDegrees(keyboardRenderer, pitchScaleModel, bounds, graphics, clipRect, rs);
        }
    } else {
        origFn(keyboardRenderer, pitchScaleModel, bounds, graphics, clipRect);
    }
}

struct PeModuleView {
    uint8_t* base = nullptr;
    size_t imageSize = 0;
    const uint8_t* textStart = nullptr;
    size_t textSize = 0;
    const uint8_t* rdataStart = nullptr;
    size_t rdataSize = 0;
};

bool ParsePeModule(HMODULE mod, PeModuleView& out) noexcept {
    out = {};
    if (!mod) {
        return false;
    }
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x10000) {
        return false;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }

    out.base = base;
    out.imageSize = nt->OptionalHeader.SizeOfImage;

    const IMAGE_SECTION_HEADER* secs = IMAGE_FIRST_SECTION(nt);
    const WORD numSecs = nt->FileHeader.NumberOfSections;
    for (WORD i = 0; i < numSecs; ++i) {
        const IMAGE_SECTION_HEADER& s = secs[i];
        const size_t secSize = (s.Misc.VirtualSize > 0) ? s.Misc.VirtualSize : s.SizeOfRawData;
        if (s.VirtualAddress == 0 || secSize == 0 ||
            static_cast<size_t>(s.VirtualAddress) + secSize > out.imageSize) {
            continue;
        }
        if (!out.textStart && std::memcmp(s.Name, ".text", 5) == 0 && (s.Name[5] == '\0')) {
            out.textStart = base + s.VirtualAddress;
            out.textSize = secSize;
        } else if (!out.rdataStart && std::memcmp(s.Name, ".rdata", 6) == 0 && (s.Name[6] == '\0')) {
            out.rdataStart = base + s.VirtualAddress;
            out.rdataSize = secSize;
        }
    }
    return out.textStart != nullptr && out.textSize > 0;
}

struct ParsedPattern {
    uint8_t bytes[96] = {};
    uint8_t mask[96] = {};
    size_t len = 0;
    size_t fixedPrefixLen = 0;
};

int HexNibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool CompilePattern(const char* patStr, ParsedPattern& out) noexcept {
    out = {};
    if (!patStr) {
        return false;
    }
    const char* p = patStr;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            ++p;
        }
        if (!*p) {
            break;
        }
        if (out.len >= sizeof(out.bytes)) {
            return false;
        }
        if (p[0] == '?' && p[1] == '?') {
            out.bytes[out.len] = 0;
            out.mask[out.len] = 0;
            ++out.len;
            p += 2;
        } else {
            const int hi = HexNibble(p[0]);
            const int lo = HexNibble(p[1]);
            if (hi < 0 || lo < 0) {
                return false;
            }
            out.bytes[out.len] = static_cast<uint8_t>((hi << 4) | lo);
            out.mask[out.len] = 1;
            ++out.len;
            p += 2;
        }
    }
    while (out.fixedPrefixLen < out.len && out.mask[out.fixedPrefixLen] == 1) {
        ++out.fixedPrefixLen;
    }
    return out.len > 0 && out.fixedPrefixLen > 0;
}

bool MatchesAt(const uint8_t* addr, const ParsedPattern& pat) noexcept {
    if (std::memcmp(addr, pat.bytes, pat.fixedPrefixLen) != 0) {
        return false;
    }
    for (size_t i = pat.fixedPrefixLen; i < pat.len; ++i) {
        if (pat.mask[i] && addr[i] != pat.bytes[i]) {
            return false;
        }
    }
    return true;
}

// 两级字节码定位：优先 O(1) 验证基线 RVA；不同宿主版本自动在 .text 全段执行唯一 AOB 扫描
uint8_t* ResolveByPattern(const PeModuleView& pe, const BytePattern& spec) noexcept {
    ParsedPattern pat{};
    if (!CompilePattern(spec.pattern, pat) || !pe.textStart || pe.textSize < pat.len) {
        return nullptr;
    }

    // Tier 1: 基线 RVA 快速路径（边界严格限定在 .text 段内）
    const uintptr_t textStartRva = static_cast<uintptr_t>(pe.textStart - pe.base);
    if (spec.hintRva >= textStartRva &&
        spec.hintRva - textStartRva + pat.len <= pe.textSize) {
        uint8_t* candidate = pe.base + spec.hintRva;
        if (MatchesAt(candidate, pat)) {
            return candidate;
        }
    }

    // Tier 2: 跨版本 .text 全局唯一字节码扫描（必须严格命中 1 次，0 次或 >=2 次均拒绝激活）
    const uint8_t firstByte = pat.bytes[0];
    const uint8_t* scan = pe.textStart;
    const uint8_t* const scanEnd = pe.textStart + pe.textSize - pat.len;
    const uint8_t* uniqueHit = nullptr;
    size_t hitCount = 0;

    while (scan <= scanEnd) {
        const auto* found = static_cast<const uint8_t*>(
            std::memchr(scan, firstByte, static_cast<size_t>(scanEnd - scan) + 1));
        if (!found) {
            break;
        }
        if (MatchesAt(found, pat)) {
            uniqueHit = found;
            ++hitCount;
            if (hitCount >= 2) {
                StateSync::LogFormat("Pattern '%s' ambiguous (>=2 hits in .text); skipping.", spec.name);
                return nullptr;
            }
        }
        scan = found + 1;
    }

    if (hitCount == 1 && uniqueHit) {
        StateSync::LogFormat("Pattern '%s' resolved via AOB at RVA 0x%llX (baseline 0x%llX).",
                             spec.name,
                             static_cast<unsigned long long>(uniqueHit - pe.base),
                             static_cast<unsigned long long>(spec.hintRva));
        return const_cast<uint8_t*>(uniqueHit);
    }

    StateSync::LogFormat("Pattern '%s' not found in .text; skipping.", spec.name);
    return nullptr;
}

bool HasPatternInWindow(const PeModuleView& pe, const uint8_t* windowStart, size_t windowSize, const BytePattern& spec) noexcept {
    ParsedPattern pat{};
    if (!CompilePattern(spec.pattern, pat) || !windowStart || !pe.textStart) {
        return false;
    }
    const uint8_t* const textEnd = pe.textStart + pe.textSize;
    if (windowStart < pe.textStart || windowStart >= textEnd) {
        return false;
    }
    const size_t avail = static_cast<size_t>(textEnd - windowStart);
    const size_t len = (windowSize < avail) ? windowSize : avail;
    if (len < pat.len) {
        return false;
    }
    const uint8_t* scan = windowStart;
    const uint8_t* const scanEnd = windowStart + len - pat.len;
    while (scan <= scanEnd) {
        const auto* found = static_cast<const uint8_t*>(
            std::memchr(scan, pat.bytes[0], static_cast<size_t>(scanEnd - scan) + 1));
        if (!found) {
            break;
        }
        if (MatchesAt(found, pat)) {
            return true;
        }
        scan = found + 1;
    }
    return false;
}

// 在 .rdata 动态定位 MusicTimeLine 虚表（紧邻槽位 +0x158=drawBackground, +0x160=drawVerticalGrid）
uintptr_t FindMusicTimeLineVtable(const PeModuleView& pe, const void* drawBgFn, const void* drawVertGridFn) noexcept {
    if (!pe.rdataStart || pe.rdataSize < kMusicTimeLineDrawBgVtableOffset + 16 || !drawBgFn || !drawVertGridFn) {
        return 0;
    }
    const uintptr_t bgAddr = reinterpret_cast<uintptr_t>(drawBgFn);
    const uintptr_t vgAddr = reinterpret_cast<uintptr_t>(drawVertGridFn);
    const size_t startOff = (kMusicTimeLineDrawBgVtableOffset + 7) & ~static_cast<size_t>(7);
    for (size_t off = startOff; off + 16 <= pe.rdataSize; off += 8) {
        uintptr_t p0 = 0;
        uintptr_t p1 = 0;
        std::memcpy(&p0, pe.rdataStart + off, sizeof(p0));
        std::memcpy(&p1, pe.rdataStart + off + 8, sizeof(p1));
        if (p0 == bgAddr && p1 == vgAddr) {
            return reinterpret_cast<uintptr_t>(pe.rdataStart + off - kMusicTimeLineDrawBgVtableOffset);
        }
    }
    return 0;
}

// 在 cclgui.dll .text 动态定位 WindowManager 单例（扫描 lea rcx, [rip+disp32]; call getActiveWindow）
void* FindCclGuiWindowManager(const PeModuleView& pe, const uint8_t* getActiveWindowAddr) noexcept {
    if (!pe.textStart || pe.textSize < 12 || !getActiveWindowAddr) {
        return nullptr;
    }
    const uint8_t* const end = pe.textStart + pe.textSize - 12;
    void* resolved = nullptr;
    size_t agreeCount = 0;

    for (const uint8_t* p = pe.textStart; p <= end; ++p) {
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x0D && p[7] == 0xE8) {
            int32_t callDisp = 0;
            std::memcpy(&callDisp, p + 8, sizeof(callDisp));
            const uint8_t* callTarget = p + 12 + callDisp;
            if (callTarget != getActiveWindowAddr) {
                continue;
            }
            int32_t leaDisp = 0;
            std::memcpy(&leaDisp, p + 3, sizeof(leaDisp));
            auto* mgr = const_cast<uint8_t*>(p + 7 + leaDisp);
            if (mgr < pe.base || mgr >= pe.base + pe.imageSize) {
                continue;
            }
            if (!resolved) {
                resolved = mgr;
                agreeCount = 1;
            } else if (resolved == mgr) {
                ++agreeCount;
            } else {
                StateSync::Log("cclgui WindowManager call sites conflict; disabling Auto-Pin.");
                return nullptr;
            }
        }
    }
    return (agreeCount >= 2) ? resolved : nullptr;
}

void LogHostModuleInfo(HMODULE hostModule) {
    wchar_t exePath[MAX_PATH] = {};
    if (GetModuleFileNameW(hostModule, exePath, MAX_PATH) == 0) {
        return;
    }
    const wchar_t* exeName = std::wcsrchr(exePath, L'\\');
    exeName = exeName ? (exeName + 1) : exePath;

    char utf8Name[128] = {};
    WideCharToMultiByte(CP_UTF8, 0, exeName, -1, utf8Name, static_cast<int>(sizeof(utf8Name)), nullptr, nullptr);

    DWORD handle = 0;
    const DWORD infoSize = GetFileVersionInfoSizeW(exePath, &handle);
    if (infoSize == 0) {
        StateSync::LogFormat("Host binary: %s (FileVersion unavailable); using bytecode signature resolution.", utf8Name);
        return;
    }

    std::vector<uint8_t> infoBuf(infoSize);
    if (!GetFileVersionInfoW(exePath, 0, infoSize, infoBuf.data())) {
        return;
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
        const bool isBaseline = (wcscmp(fileVersion, kBaselineFileVersion) == 0);
        StateSync::LogFormat("Host binary: %s, FileVersion: %s (%s; bytecode-gated activation).",
                             utf8Name, utf8Ver, isBaseline ? "baseline" : "non-baseline AOB mode");
    }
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

    LogHostModuleInfo(hostModule);

    PeModuleView hostPe{};
    if (!ParsePeModule(hostModule, hostPe)) {
        StateSync::Log("ScaleHooks::Install: failed to parse host PE sections; hooks stay disabled.");
        return false;
    }

    int installedHooks = 0;
    int activeGroups = 0;

    // 1. Scale Grid（跟随调式背景网格）
    bool gridReady = false;
    if (uint8_t* addr = ResolveByPattern(hostPe, kPatDrawGrid)) {
        if (HasPatternInWindow(hostPe, addr, 0x700, kPatDrawGridSnapCheck)) {
            if (g_drawGridHook.Install(addr, reinterpret_cast<void*>(&DetourDrawGrid), addr, kPatDrawGrid.prologueBytes)) {
                gridReady = true;
                ++installedHooks;
                ++activeGroups;
            }
        } else {
            StateSync::Log("drawGrid snap branch bytecode mismatch; skipping Scale Grid hook.");
        }
    }

    // 2. Piano Keyboard（跟随调式琴键 / 主音标记）+ 可选子能力：琴键首调音级
    bool keyboardReady = false;
    bool degreesReady = false;
    if (uint8_t* addr = ResolveByPattern(hostPe, kPatDrawKeyboard)) {
        if (ResolveByPattern(hostPe, kPatDrawKeySnapCheck) != nullptr) {
            uint8_t* drawKeyLabelAddr = ResolveByPattern(hostPe, kPatDrawKeyLabel);
            uint8_t* degreeToStrAddr = ResolveByPattern(hostPe, kPatDegreeToString);
            if (drawKeyLabelAddr && degreeToStrAddr) {
                g_drawKeyLabelFn = reinterpret_cast<DrawKeyLabelFn>(drawKeyLabelAddr);
                g_degreeToStringFn = reinterpret_cast<DegreeToStringFn>(degreeToStrAddr);
                degreesReady = true;
            } else {
                g_drawKeyLabelFn = nullptr;
                g_degreeToStringFn = nullptr;
            }
            if (g_drawKeyboardHook.Install(addr, reinterpret_cast<void*>(&DetourDrawKeyboard), addr, kPatDrawKeyboard.prologueBytes)) {
                keyboardReady = true;
                ++installedHooks;
                ++activeGroups;
            }
        } else {
            StateSync::Log("drawKey snap branch bytecode mismatch; skipping Piano Keyboard hook.");
        }
    }

    // 3. Piano Roll Light Theme（浅色钢琴卷帘网格 + 可选深色播放线）
    bool themeReady = false;
    bool cursorReady = false;
    {
        uint8_t* bgAddr = ResolveByPattern(hostPe, kPatDrawMusicBg);
        uint8_t* vgAddr = ResolveByPattern(hostPe, kPatDrawVertGrid);
        if (bgAddr && vgAddr) {
            const uintptr_t vt = FindMusicTimeLineVtable(hostPe, bgAddr, vgAddr);
            if (vt != 0) {
                g_musicTimeLineVtable.store(vt, std::memory_order_release);
            }
            if (g_drawMusicBgHook.Install(bgAddr, reinterpret_cast<void*>(&DetourDrawMusicBackground), bgAddr, kPatDrawMusicBg.prologueBytes)) {
                if (g_drawVertGridHook.Install(vgAddr, reinterpret_cast<void*>(&DetourDrawVertGrid), vgAddr, kPatDrawVertGrid.prologueBytes)) {
                    themeReady = true;
                    installedHooks += 2;
                    ++activeGroups;
                } else {
                    g_drawMusicBgHook.Uninstall();
                }
            }
        }
        uint8_t* updCursorAddr = ResolveByPattern(hostPe, kPatUpdateCursorColor);
        uint8_t* setCursorAddr = ResolveByPattern(hostPe, kPatCursorSpriteSetColor);
        if (updCursorAddr && setCursorAddr) {
            g_cursorSpriteSetColorFn = reinterpret_cast<CursorSpriteSetColorFn>(setCursorAddr);
            if (g_updateCursorColorHook.Install(updCursorAddr, reinterpret_cast<void*>(&DetourUpdateCursorColor), updCursorAddr, kPatUpdateCursorColor.prologueBytes)) {
                cursorReady = true;
                ++installedHooks;
            } else {
                g_cursorSpriteSetColorFn = nullptr;
            }
        }
    }

    // 4. Out-of-Scale Note Alert（调外音警示着色，动态识别 MusicEventTheme 虚表）
    bool outOfScaleReady = false;
    if (uint8_t* addr = ResolveByPattern(hostPe, kPatComputeNoteColors)) {
        g_musicEventRendererVtable.store(0, std::memory_order_release);
        g_nonMusicEventRendererVtable.store(0, std::memory_order_release);
        if (g_computeNoteColorsHook.Install(addr, reinterpret_cast<void*>(&DetourComputeNoteColors), addr, kPatComputeNoteColors.prologueBytes)) {
            outOfScaleReady = true;
            ++installedHooks;
            ++activeGroups;
        }
    }

    // 5. Chord Track Scale Follow（实时跟随和弦轨推导参考音阶）
    bool chordFollowReady = false;
    if (uint8_t* addr = ResolveByPattern(hostPe, kPatEditorChordsUpdate)) {
        if (g_editorChordsUpdateHook.Install(addr, reinterpret_cast<void*>(&DetourEditorChordsUpdate), addr, kPatEditorChordsUpdate.prologueBytes)) {
            chordFollowReady = true;
            ++installedHooks;
            ++activeGroups;
        }
    }

    // 6. Transport Tempo Playhead Bar Lock（停止态变速保持播放线所在小节）
    bool tempoLockReady = false;
    if (uint8_t* addr = ResolveByPattern(hostPe, kPatTransportParamChanged)) {
        if (g_transportParamChangedHook.Install(addr, reinterpret_cast<void*>(&DetourTransportParamChanged), addr, kPatTransportParamChanged.prologueBytes)) {
            tempoLockReady = true;
            ++installedHooks;
            ++activeGroups;
        }
    }

    // 7. Plugin Auto-Pin（仅当宿主 3 个生命周期入口 + cclgui.dll 全部字节码与 WindowManager 均匹配时激活）
    g_autoPinAvailable = false;
    g_cclGuiSetPinnedFn = nullptr;
    g_cclGuiFindDetachedFrameFn = nullptr;
    g_cclGuiGetActiveWindowFn = nullptr;
    g_cclGuiWindowManager = nullptr;
    if (HMODULE cclGui = GetModuleHandleW(L"cclgui.dll")) {
        PeModuleView guiPe{};
        if (ParsePeModule(cclGui, guiPe)) {
            uint8_t* setPinnedAddr = ResolveByPattern(guiPe, kPatCclGuiSetPinned);
            uint8_t* findFrameAddr = ResolveByPattern(guiPe, kPatCclGuiFindDetachedFrame);
            uint8_t* getActiveWinAddr = ResolveByPattern(guiPe, kPatCclGuiGetActiveWindow);
            void* winMgr = getActiveWinAddr ? FindCclGuiWindowManager(guiPe, getActiveWinAddr) : nullptr;
            uint8_t* createViewAddr = ResolveByPattern(hostPe, kPatPlugInEditorCreateView);
            uint8_t* restoreAddr = ResolveByPattern(hostPe, kPatDeviceMgrRestore);
            uint8_t* followAddr = ResolveByPattern(hostPe, kPatDeviceMgrFollow);

            if (setPinnedAddr && findFrameAddr && getActiveWinAddr && winMgr &&
                createViewAddr && restoreAddr && followAddr) {
                g_cclGuiSetPinnedFn = reinterpret_cast<CclGuiSetPinnedFn>(setPinnedAddr);
                g_cclGuiFindDetachedFrameFn = reinterpret_cast<CclGuiFindDetachedFrameFn>(findFrameAddr);
                g_cclGuiGetActiveWindowFn = reinterpret_cast<CclGuiGetActiveWindowFn>(getActiveWinAddr);
                g_cclGuiWindowManager = winMgr;

                CreateHostDispatchWindow();
                const bool ok1 = g_plugInEditorCreateViewHook.Install(
                    createViewAddr, reinterpret_cast<void*>(&DetourPlugInEditorCreateView),
                    createViewAddr, kPatPlugInEditorCreateView.prologueBytes);
                const bool ok2 = ok1 && g_deviceMgrRestoreHook.Install(
                    restoreAddr, reinterpret_cast<void*>(&DetourDeviceEditorManagerRestore),
                    restoreAddr, kPatDeviceMgrRestore.prologueBytes);
                const bool ok3 = ok2 && g_deviceMgrFollowHook.Install(
                    followAddr, reinterpret_cast<void*>(&DetourDeviceEditorManagerFollow),
                    followAddr, kPatDeviceMgrFollow.prologueBytes);

                if (ok3) {
                    g_autoPinAvailable = true;
                    installedHooks += 3;
                    ++activeGroups;
                } else {
                    g_deviceMgrFollowHook.Uninstall();
                    g_deviceMgrRestoreHook.Uninstall();
                    g_plugInEditorCreateViewHook.Uninstall();
                    DestroyHostDispatchWindow();
                    g_cclGuiSetPinnedFn = nullptr;
                    g_cclGuiFindDetachedFrameFn = nullptr;
                    g_cclGuiGetActiveWindowFn = nullptr;
                    g_cclGuiWindowManager = nullptr;
                }
            }
        }
    }

    if (installedHooks == 0) {
        StateSync::Log("No hook bytecode signatures matched this host binary; native hooks stay disabled.");
        return false;
    }

    g_hooksActive.store(true, std::memory_order_release);
    StateSync::LogFormat(
        "ScaleHooks active (%d/11 hooks, %d/7 groups: grid=%d key=%d deg=%d theme=%d cursor=%d alert=%d chord=%d tempo=%d autoPin=%d).",
        installedHooks, activeGroups,
        gridReady ? 1 : 0, keyboardReady ? 1 : 0, degreesReady ? 1 : 0,
        themeReady ? 1 : 0, cursorReady ? 1 : 0, outOfScaleReady ? 1 : 0,
        chordFollowReady ? 1 : 0, tempoLockReady ? 1 : 0, g_autoPinAvailable ? 1 : 0);
    StateSync::RequestHostRepaint();
    return true;
}

void ScaleHooks::Uninstall() {
    if (!g_hooksActive.exchange(false, std::memory_order_acq_rel)) {
        return;
    }

    g_transportParamChangedHook.Uninstall();
    g_updateCursorColorHook.Uninstall();
    g_deviceMgrFollowHook.Uninstall();
    g_deviceMgrRestoreHook.Uninstall();
    g_plugInEditorCreateViewHook.Uninstall();
    g_editorChordsUpdateHook.Uninstall();
    g_computeNoteColorsHook.Uninstall();
    g_drawVertGridHook.Uninstall();
    g_drawMusicBgHook.Uninstall();
    g_drawKeyboardHook.Uninstall();
    g_drawGridHook.Uninstall();

    DestroyHostDispatchWindow();

    // 等待正在执行的绘制回调退出，确保安全卸载
    for (int i = 0; i < 100 && g_activeDetourCalls.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(5);
    }
    ReleaseDegreeStringCache();

    StateSync::Log("ScaleHooks uninstalled and original bytes restored.");
}

bool ScaleHooks::IsInstalled() noexcept {
    return g_hooksActive.load(std::memory_order_acquire);
}

} // namespace fsa
