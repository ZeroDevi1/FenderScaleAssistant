#include "somf/mod_api.h"

#include <atomic>
#include <cstdint>

namespace somf::mods::transport_plus {

namespace {

constexpr BytePattern kPatTransportParamChanged = {
    "transportPlus.paramChanged", 0xD47690,
    "48 8B C4 48 89 58 08 48 89 70 20 55 57 41 54 41 56 41 57 48 8D 68 A1 48 81 EC A0 00 00 00 "
    "0F 29 70 C8 0F 29 78 B8 44 0F 29 40 A8 48 8B F2 4C 8B F1 45 33 E4 "
    "48 8B 02 48 8B CA FF 50 78 83 C0 96"
};

// ABI 契约探针：验证 param->getTag 槽位 (+0x78) 与 observer->transport 偏移 (+0x140)
constexpr AbiOffsetProbe kProbeParamGetTag = {
    "param.getTag(+0x78)",
    "FF 50 ?? 83 C0 96 83 F8 16",
    0x80, 2, 1, false, 0x78, true, 0, 0
};

constexpr AbiOffsetProbe kProbeObserverTransport = {
    "transportObserver.transport(+0x140)",
    "49 8B 8E ?? ?? ?? ?? 48 8B 11",
    0x120, 3, 4, false, 0x140, false, 0x80, 0x400
};

constexpr uint32_t kParamTagTempo = 0x7E;
constexpr uint32_t kParamTagTapTempo = 0x7F;
constexpr size_t kComAddRefVtableOffset = 0x08;
constexpr size_t kComReleaseVtableOffset = 0x10;
constexpr size_t kParamGetTagVtableOffset = 0x78;
constexpr size_t kTransportIsPlayingVtableOffset = 0x28;
constexpr size_t kTransportLocateVtableOffset = 0x30;
constexpr size_t kTransportGetTimeScaleVtableOffset = 0x1B8;
constexpr size_t kTransportGetPositionVtableOffset = 0x1C0;
constexpr int32_t kTimeFormatMusical = 2;

struct TimePosition {
    void* timeScale = nullptr;
    int32_t format = 0;
    int32_t padding = 0;
    double value = 0.0;
};
static_assert(sizeof(TimePosition) == 24, "TimePosition must be 24 bytes");

using TransportParamChangedFn = void (*)(void* observer, void* param);

HookHandle g_transportHook;
std::atomic<bool> g_lockPlayheadBarOnTempo{true};
std::atomic<size_t> g_transportFieldOffset{0x140};
thread_local bool g_inTempoRelocate = false;

template <typename Fn>
Fn GetVtableMethod(void* obj, size_t offset) noexcept {
    auto* vtable = *reinterpret_cast<uint8_t* const*>(obj);
    return *reinterpret_cast<Fn const*>(vtable + offset);
}

void DetourTransportParamChanged(void* observer, void* param) {
    ScopedHookCall guard(g_transportHook);
    auto origFn = g_transportHook.Next<TransportParamChangedFn>();
    if (!origFn) return;
    if (!guard.ShouldRun() || g_inTempoRelocate ||
        !g_lockPlayheadBarOnTempo.load(std::memory_order_relaxed) ||
        !observer || !param) {
        origFn(observer, param);
        return;
    }

    using GetTagFn = uint32_t (*)(void*);
    const uint32_t tag = GetVtableMethod<GetTagFn>(param, kParamGetTagVtableOffset)(param);
    if (tag != kParamTagTempo && tag != kParamTagTapTempo) {
        origFn(observer, param);
        return;
    }

    const size_t transportOff = g_transportFieldOffset.load(std::memory_order_acquire);
    void* transport = *reinterpret_cast<void**>(static_cast<uint8_t*>(observer) + transportOff);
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

class TransportPlusMod final : public IMod {
public:
    const char* Id() const noexcept override { return "transport-plus"; }
    const char* DisplayName() const noexcept override { return "Transport Plus"; }
    int Priority() const noexcept override { return 30; }

    ModActivationResult Activate(const ModContext& ctx) override {
        ModActivationResult res{};
        res.abiChecksTotal = 2;
        if (!ctx.hostPe) {
            res.detail = "host PE unavailable";
            return res;
        }

        const auto& pe = *ctx.hostPe;
        uint8_t* addr = SignatureResolver::ResolvePattern(pe, kPatTransportParamChanged);
        if (!addr) {
            res.detail = "transportParamChanged signature missing";
            return res;
        }

        const auto pTag = SignatureResolver::VerifyAbiProbe(pe, addr, kProbeParamGetTag);
        const auto pTrans = SignatureResolver::VerifyAbiProbe(pe, addr, kProbeObserverTransport);
        if (pTag.ok) ++res.abiChecksPassed;
        if (pTrans.ok) ++res.abiChecksPassed;

        if (!pTag.ok || !pTrans.ok) {
            res.detail = !pTag.ok ? pTag.reason : pTrans.reason;
            return res;
        }

        // 动态采用从宿主机器码提取的 ITransport* 偏移量
        g_transportFieldOffset.store(static_cast<size_t>(pTrans.extractedValue), std::memory_order_release);

        if (!HookRegistry::RegisterHook(
                Id(), "transportParamChanged", addr,
                reinterpret_cast<void*>(&DetourTransportParamChanged),
                g_transportHook, HookPolicy::Exclusive, false)) {
            res.status = ModHealthStatus::Failed;
            res.detail = "failed to hook transportParamChanged";
            return res;
        }

        res.status = ModHealthStatus::Active;
        res.installedHooks = 1;
        res.detail = "tempo bar lock ready";
        return res;
    }

    void OnStateChanged(const StateSnapshot& state) override {
        const bool active = IsEnabledInState(state) && state.GetBool("lock_playhead_bar_on_tempo", true);
        g_lockPlayheadBarOnTempo.store(active, std::memory_order_release);
        HookRegistry::SetHookEnabled(g_transportHook, active);
    }
};

} // namespace

} // namespace somf::mods::transport_plus

SOMF_REGISTER_MOD(somf::mods::transport_plus::TransportPlusMod)
