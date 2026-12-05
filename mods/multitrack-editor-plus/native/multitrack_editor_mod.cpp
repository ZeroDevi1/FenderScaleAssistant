#include "somf/mod_api.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace somf::mods::multitrack_editor {

namespace {

// 与 scale-assistant 共享同一目标函数，通过 HookPolicy::Chainable 无冲突链式共存
constexpr BytePattern kPatComputeNoteColors = {
    "multitrack.computeNoteColors", 0x10F1010,
    "48 8B C4 55 53 56 57 41 55 41 56 41 57 48 8D 68 A9 48 81 EC F0 00 00 00 "
    "0F 29 70 B8 48 8B F1 0F 29 78 A8 48 8D 0D ?? ?? ?? ?? "
    "44 0F 29 48 88 4D 8B F9 44 0F 29 98 68 FF FF FF 4D 8B F0"
};

// ABI 契约探针：验证 computeNoteColors 内对背景/非活动轨标志位 (flags & 0x0C) 的原生淡化分支
constexpr AbiOffsetProbe kProbeBgNoteAlphaBranch = {
    "computeNoteColors.bgNoteFlags(flags&0x0C)",
    "41 F6 C7 0C 0F 84 ?? ?? ?? ?? 41 0F B6 03 F3 0F 10 0D",
    0xB00, 0, 0, false, 0, true, 0, 0
};

// ABI 契约探针：验证 NoteEvent::flags (+0x48) 静音位 0x1000
constexpr AbiOffsetProbe kProbeNoteMutedFlags = {
    "computeNoteColors.noteEvent.muted(+0x48)",
    "F7 43 ?? 00 10 00 00",
    0xA80, 2, 1, false, 0x48, true, 0, 0
};

constexpr size_t kNoteEventFlagsOffset = 0x48;
constexpr uint32_t kNoteFlagMuted = 0x1000u;

// flags (5th param of computeNoteColors):
// 0x01 = selected, 0x04 / 0x08 = background / inactive-part note (host dims to 60% fill / 40% border)
constexpr uint32_t kDrawFlagSelected = 0x01u;
constexpr uint32_t kDrawFlagBackgroundMask = 0x0Cu;

constexpr int kOpacityPercentTable[7] = { 60, 15, 30, 45, 65, 85, 100 };

struct NoteColorResult {
    uint32_t velocityFillColor = 0;
    uint32_t bodyFillColor = 0;
    uint32_t borderColor = 0;
    uint32_t padding0C = 0;
    uint8_t* noteEventPtr = nullptr;
    uint8_t hideVelocityBar = 0;
};

struct MultiTrackState {
    bool enabled = true;
    int opacityPreset = 0; // 0 = 宿主默认(60%), 1..6 = 自定义 15%..100%
    int colorMode = 0;     // 0 = 保持轨色, 1 = 柔和降饱和, 2 = 鬼影淡灰
    bool hideBgVel = false;
};

using ComputeNoteColorsFn = bool (*)(void*, NoteColorResult*, const void*, const void*, uint32_t);

HookHandle g_computeNoteColorsHook;
VtableTypeCache g_musicEventThemeCache;
std::atomic<uint32_t> g_packedState{0};

uint32_t PackState(const MultiTrackState& s) noexcept {
    uint32_t v = 0;
    if (s.enabled) v |= 1u;
    if (s.hideBgVel) v |= (1u << 1);
    v |= (static_cast<uint32_t>(std::clamp(s.opacityPreset, 0, 6)) & 0x7u) << 2;
    v |= (static_cast<uint32_t>(std::clamp(s.colorMode, 0, 2)) & 0x3u) << 5;
    return v;
}

MultiTrackState LoadState() noexcept {
    const uint32_t v = g_packedState.load(std::memory_order_acquire);
    MultiTrackState s{};
    s.enabled = (v & 1u) != 0;
    s.hideBgVel = (v & (1u << 1)) != 0;
    s.opacityPreset = static_cast<int>((v >> 2) & 0x7u);
    s.colorMode = static_cast<int>((v >> 5) & 0x3u);
    return s;
}

inline uint32_t RescaleAlpha(uint32_t argb, float factor, uint8_t minAlpha) noexcept {
    const uint32_t a = (argb >> 24) & 0xFFu;
    if (a == 0) return argb;
    const float scaled = static_cast<float>(a) * factor;
    const int clamped = std::clamp(static_cast<int>(std::lround(scaled)), static_cast<int>(minAlpha), 255);
    return (argb & 0x00FFFFFFu) | (static_cast<uint32_t>(clamped) << 24);
}

inline uint32_t AdjustSaturation(uint32_t argb, int mode) noexcept {
    if (mode <= 0) return argb;
    // CCL 颜色内存布局为 RGBA (low bytes = R, G, B, high byte = A) 或 BGRA，取加权中性灰对 RGB/BGR 对称稳定
    const int c0 = static_cast<int>(argb & 0xFFu);
    const int c1 = static_cast<int>((argb >> 8) & 0xFFu);
    const int c2 = static_cast<int>((argb >> 16) & 0xFFu);
    const int luma = (c0 * 28 + c1 * 59 + c2 * 13) / 100;

    int r0, r1, r2;
    if (mode == 1) {
        // 柔和降饱和（55% 趋向中性灰）
        r0 = (c0 * 45 + luma * 55) / 100;
        r1 = (c1 * 45 + luma * 55) / 100;
        r2 = (c2 * 45 + luma * 55) / 100;
    } else {
        // 鬼影淡灰（100% 中性灰，微调亮度保持可读）
        const int g = std::clamp(luma, 92, 188);
        r0 = g;
        r1 = g;
        r2 = g;
    }
    return (argb & 0xFF000000u) |
           (static_cast<uint32_t>(r0 & 0xFF)) |
           (static_cast<uint32_t>(r1 & 0xFF) << 8) |
           (static_cast<uint32_t>(r2 & 0xFF) << 16);
}

bool DetourComputeNoteColors(
    void* musicEventRenderer,
    NoteColorResult* out,
    const void* noteDrawInfo,
    const void* palette,
    uint32_t flags) {
    ScopedHookCall guard(g_computeNoteColorsHook);
    auto origFn = g_computeNoteColorsHook.Next<ComputeNoteColorsFn>();
    if (!origFn) return false;

    const bool ok = origFn(musicEventRenderer, out, noteDrawInfo, palette, flags);
    if (!ok || !guard.ShouldRun() || !musicEventRenderer || !out || !out->noteEventPtr) {
        return ok;
    }

    // 仅处理多轨背景/非活动轨音符，且不干扰当前选中音符
    if ((flags & kDrawFlagBackgroundMask) == 0 || (flags & kDrawFlagSelected) != 0) {
        return ok;
    }

    const MultiTrackState st = LoadState();
    if (!st.enabled || (st.opacityPreset == 0 && st.colorMode == 0 && !st.hideBgVel)) {
        return ok;
    }

    if (!g_musicEventThemeCache.Matches(musicEventRenderer, "MusicEventTheme")) {
        return ok;
    }

    // 1. 调整背景音符透明度（以宿主原生 60% 为基准重映射至 15%..100%）
    if (st.opacityPreset > 0 && st.opacityPreset < 7) {
        uint32_t noteFlags = 0;
        std::memcpy(&noteFlags, out->noteEventPtr + kNoteEventFlagsOffset, sizeof(noteFlags));
        const bool isMuted = (noteFlags & kNoteFlagMuted) != 0;

        const float targetPct = static_cast<float>(kOpacityPercentTable[st.opacityPreset]);
        const float factor = targetPct / 60.0f;
        const uint8_t minFillAlpha = isMuted ? 10 : 14;
        const uint8_t minBorderAlpha = isMuted ? 12 : 18;

        out->bodyFillColor = RescaleAlpha(out->bodyFillColor, factor, minFillAlpha);
        out->velocityFillColor = RescaleAlpha(out->velocityFillColor, factor, minFillAlpha);
        out->borderColor = RescaleAlpha(out->borderColor, factor, minBorderAlpha);
    }

    // 2. 调整背景音符饱和度/鬼影灰化
    if (st.colorMode > 0) {
        out->bodyFillColor = AdjustSaturation(out->bodyFillColor, st.colorMode);
        out->velocityFillColor = AdjustSaturation(out->velocityFillColor, st.colorMode);
        out->borderColor = AdjustSaturation(out->borderColor, st.colorMode);
    }

    // 3. 可选隐藏背景音符内部力度条，降低多轨视觉杂讯
    if (st.hideBgVel) {
        out->hideVelocityBar = 1;
    }

    return ok;
}

class MultiTrackEditorMod final : public IMod {
public:
    const char* Id() const noexcept override { return "multitrack-editor-plus"; }
    const char* DisplayName() const noexcept override { return "Multi-track Editor Plus"; }
    int Priority() const noexcept override { return 60; }

    ModActivationResult Activate(const ModContext& ctx) override {
        ModActivationResult res{};
        res.abiChecksTotal = 2;

        if (!ctx.hostPe || !ctx.hostPe->base) {
            res.status = ModHealthStatus::Skipped;
            res.detail = "host PE unavailable";
            return res;
        }

        uint8_t* fnAddr = SignatureResolver::ResolvePattern(*ctx.hostPe, kPatComputeNoteColors);
        if (!fnAddr) {
            res.status = ModHealthStatus::Degraded;
            res.detail = "computeNoteColors signature not found";
            return res;
        }

        const auto pBg = SignatureResolver::VerifyAbiProbe(*ctx.hostPe, fnAddr, kProbeBgNoteAlphaBranch);
        if (!pBg.ok) {
            res.status = ModHealthStatus::Degraded;
            res.detail = pBg.reason;
            return res;
        }
        ++res.abiChecksPassed;

        const auto pMuted = SignatureResolver::VerifyAbiProbe(*ctx.hostPe, fnAddr, kProbeNoteMutedFlags);
        if (!pMuted.ok) {
            res.status = ModHealthStatus::Degraded;
            res.detail = pMuted.reason;
            return res;
        }
        ++res.abiChecksPassed;

        if (!HookRegistry::RegisterHook(
                Id(),
                "computeNoteColors.multitrack",
                fnAddr,
                reinterpret_cast<void*>(&DetourComputeNoteColors),
                g_computeNoteColorsHook,
                HookPolicy::Chainable)) {
            res.status = ModHealthStatus::Failed;
            res.detail = "HookRegistry::RegisterHook failed";
            return res;
        }

        res.installedHooks = 1;
        res.status = ModHealthStatus::Active;
        res.detail = "Chainable Multi-track background note renderer ready";
        return res;
    }

    void OnStateChanged(const StateSnapshot& state) override {
        const bool modOn = IsEnabledInState(state);
        MultiTrackState s{};
        s.enabled = modOn;
        s.opacityPreset = state.GetInt("mt_bg_opacity", 0, 6, 0);
        s.colorMode = state.GetInt("mt_bg_color_mode", 0, 2, 0);
        s.hideBgVel = state.GetBool("mt_hide_bg_vel", false);
        g_packedState.store(PackState(s), std::memory_order_release);

        // 零开销原则：仅当 Mod 启用且实际开启了任意视觉改写时激活 Hook
        const bool needHook = modOn && (s.opacityPreset > 0 || s.colorMode > 0 || s.hideBgVel);
        HookRegistry::SetModHooksEnabled(Id(), needHook);
    }

    void OnPostDisable(bool isProcessTerminating) override {
        (void)isProcessTerminating;
        g_musicEventThemeCache.Reset();
    }
};

} // namespace

} // namespace somf::mods::multitrack_editor

SOMF_REGISTER_MOD(somf::mods::multitrack_editor::MultiTrackEditorMod)
