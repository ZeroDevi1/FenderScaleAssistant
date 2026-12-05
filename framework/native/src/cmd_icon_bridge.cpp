#include "somf/mod_api.h"

#include <atomic>
#include <cstdint>
#include <cstring>

namespace somf::core {

namespace {

// Studio Pro 8.2.0 Build 114903: GetClassIcon(IClassInfo* info, bool useFallback)
// 当宿主主主题未定义第三方 EditTask 的 ClassIcon:EditTask:MusicEdit:<name> 时，
// 回退至框架保留主题 studioonemodframework.core.retained 读取由 SkinComposer 生成的矢量图标。
constexpr BytePattern kPatGetClassIcon = {
    "core.getClassIcon", 0x1307CC0,
    "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8B EC 48 83 EC 70 "
    "44 0F B6 E2 4C 8B E9 FF 15 ?? ?? ?? ?? 4C 8B 00 48 8B C8 41 FF 50 38"
};

constexpr AbiOffsetProbe kProbeCatOffset = {
    "getClassIcon.classInfo.category(+0x50)",
    "49 8B 4D 50 48 8B 01 FF 50 20",
    0x120, 3, 1, false, 0x50, true, 0, 0
};

constexpr AbiOffsetProbe kProbeSubOffset = {
    "getClassIcon.classInfo.subCategory(+0x60)",
    "49 8B 4D 60",
    0x200, 3, 1, false, 0x60, true, 0, 0
};

constexpr AbiOffsetProbe kProbeNameOffset = {
    "getClassIcon.classInfo.name(+0x40)",
    "49 8B 4D 40",
    0x420, 3, 1, false, 0x40, true, 0, 0
};

constexpr AbiOffsetProbe kProbeGetImageCall = {
    "getClassIcon.theme.getImage(+0x58)",
    "FF 50 58 48 8B D8 48 85 C0",
    0x580, 0, 0, false, 0, true, 0, 0
};

constexpr size_t kClassInfoNameOffset = 0x40;
constexpr size_t kClassInfoCategoryOffset = 0x50;
constexpr size_t kClassInfoSubCategoryOffset = 0x60;
constexpr size_t kThemeManagerGetThemeVtableOffset = 0x28;
constexpr size_t kThemeGetImageVtableOffset = 0x58;
constexpr size_t kStrBufGetLenVtableOffset = 0x20;
constexpr size_t kStrBufEncodeVtableOffset = 0x48;
constexpr uint32_t kEncodingAscii = 0x41534349u;

// 与 GetClassIcon / Theme::getImage / ThemeManager::getTheme 栈上传参布局一致：
// [+0x00] const char* ptr (静态 ASCII 字面量或栈缓冲指针)
// [+0x08] void* buf (nullptr 表示非拥有型只读视图)
struct CclConstString {
    const char* ptr = nullptr;
    void* buf = nullptr;
};
static_assert(sizeof(CclConstString) == 16, "CclConstString layout check");

using GetClassIconFn = void* (*)(void* classInfo, uint8_t useFallback);
using GetThemeManagerFn = void* (*)();
using GetThemeByIdFn = void* (*)(void* themeManager, const CclConstString* id);
using GetImageByNameFn = void* (*)(void* theme, const CclConstString* name);
using StrBufGetLenFn = int32_t (*)(void* strBuf);
using StrBufEncodeFn = void (*)(void* strBuf, uint32_t encoding, char* dst, int32_t dstCap, void* extra);

HookHandle g_getClassIconHook;
GetThemeManagerFn* g_getThemeManagerIatSlot = nullptr;
std::atomic<bool> g_enabled{true};

template <typename Fn>
inline Fn GetVtableMethod(void* obj, size_t offset) noexcept {
    auto* vtable = *reinterpret_cast<uint8_t**>(obj);
    return *reinterpret_cast<Fn*>(vtable + offset);
}

bool AppendStringBuffer(void* strBuf, char* out, size_t outCap, size_t& pos) noexcept {
    if (!strBuf || pos >= outCap - 1) return false;
    auto getLen = GetVtableMethod<StrBufGetLenFn>(strBuf, kStrBufGetLenVtableOffset);
    const int32_t len = getLen(strBuf);
    if (len <= 0) return false;
    if (pos + static_cast<size_t>(len) + 1 > outCap) return false;
    auto encode = GetVtableMethod<StrBufEncodeFn>(strBuf, kStrBufEncodeVtableOffset);
    encode(strBuf, kEncodingAscii, out + pos, len + 1, nullptr);
    out[pos + static_cast<size_t>(len)] = '\0';
    // 与宿主 0x13081F0 行为一致：将命令名中的 '/' 替换为 '-'
    for (int32_t i = 0; i < len; ++i) {
        if (out[pos + static_cast<size_t>(i)] == '/') {
            out[pos + static_cast<size_t>(i)] = '-';
        }
    }
    pos += static_cast<size_t>(len);
    return true;
}

bool AppendLiteral(const char* lit, char* out, size_t outCap, size_t& pos) noexcept {
    if (!lit) return false;
    const size_t n = std::strlen(lit);
    if (pos + n + 1 > outCap) return false;
    std::memcpy(out + pos, lit, n + 1);
    pos += n;
    return true;
}

void* DetourGetClassIcon(void* classInfo, uint8_t useFallback) {
    ScopedHookCall guard(g_getClassIconHook);
    auto origFn = g_getClassIconHook.Next<GetClassIconFn>();
    if (!origFn) return nullptr;

    void* nativeImg = origFn(classInfo, useFallback);
    if (nativeImg != nullptr || !guard.ShouldRun() || !g_enabled.load(std::memory_order_acquire)) {
        return nativeImg;
    }
    if (!classInfo || !g_getThemeManagerIatSlot || !*g_getThemeManagerIatSlot) {
        return nullptr;
    }

    auto* base = static_cast<uint8_t*>(classInfo);
    void* catBuf = *reinterpret_cast<void**>(base + kClassInfoCategoryOffset);
    void* subBuf = *reinterpret_cast<void**>(base + kClassInfoSubCategoryOffset);
    void* nameBuf = *reinterpret_cast<void**>(base + kClassInfoNameOffset);
    if (!catBuf || !nameBuf) {
        return nullptr;
    }

    char keyBuf[320] = {};
    size_t pos = 0;
    if (!AppendLiteral("ClassIcon:", keyBuf, sizeof(keyBuf), pos)) return nullptr;
    if (!AppendStringBuffer(catBuf, keyBuf, sizeof(keyBuf), pos)) return nullptr;
    if (subBuf) {
        size_t savePos = pos;
        if (AppendLiteral(":", keyBuf, sizeof(keyBuf), pos)) {
            if (!AppendStringBuffer(subBuf, keyBuf, sizeof(keyBuf), pos)) {
                pos = savePos;
                keyBuf[pos] = '\0';
            }
        }
    }
    if (!AppendLiteral(":", keyBuf, sizeof(keyBuf), pos)) return nullptr;
    if (!AppendStringBuffer(nameBuf, keyBuf, sizeof(keyBuf), pos)) return nullptr;

    void* themeMgr = (*g_getThemeManagerIatSlot)();
    if (!themeMgr) return nullptr;

    const CclConstString somfThemeId{ "studioonemodframework.core.retained", nullptr };
    auto getTheme = GetVtableMethod<GetThemeByIdFn>(themeMgr, kThemeManagerGetThemeVtableOffset);
    void* somfTheme = getTheme(themeMgr, &somfThemeId);
    if (!somfTheme) return nullptr;

    const CclConstString iconKey{ keyBuf, nullptr };
    auto getImage = GetVtableMethod<GetImageByNameFn>(somfTheme, kThemeGetImageVtableOffset);
    return getImage(somfTheme, &iconKey);
}

class CmdIconBridgeMod final : public IMod {
public:
    const char* Id() const noexcept override { return "somf-cmd-icons"; }
    const char* DisplayName() const noexcept override { return "Framework Command Icon Bridge"; }
    int Priority() const noexcept override { return 5; }

    ModActivationResult Activate(const ModContext& ctx) override {
        ModActivationResult res{};
        res.abiChecksTotal = 4;

        if (!ctx.hostPe || !ctx.hostPe->base) {
            res.status = ModHealthStatus::Skipped;
            res.detail = "host PE unavailable";
            return res;
        }

        uint8_t* fnAddr = SignatureResolver::ResolvePattern(*ctx.hostPe, kPatGetClassIcon);
        if (!fnAddr) {
            res.status = ModHealthStatus::Degraded;
            res.detail = "GetClassIcon signature not found";
            return res;
        }

        // 验证 +0x1E 处为 FF 15 <disp32> (call qword ptr [rip + disp32] -> cclgui!GetThemeManager)
        if (fnAddr[0x1E] != 0xFF || fnAddr[0x1F] != 0x15) {
            res.status = ModHealthStatus::Degraded;
            res.detail = "GetThemeManager IAT call mismatch";
            return res;
        }

        auto checkProbe = [&](const AbiOffsetProbe& probe) -> bool {
            const auto r = SignatureResolver::VerifyAbiProbe(*ctx.hostPe, fnAddr, probe);
            if (!r.ok) {
                res.status = ModHealthStatus::Degraded;
                res.detail = r.reason;
                return false;
            }
            ++res.abiChecksPassed;
            return true;
        };

        if (!checkProbe(kProbeCatOffset)) return res;
        if (!checkProbe(kProbeSubOffset)) return res;
        if (!checkProbe(kProbeNameOffset)) return res;
        if (!checkProbe(kProbeGetImageCall)) return res;

        int32_t disp32 = 0;
        std::memcpy(&disp32, fnAddr + 0x20, sizeof(disp32));
        g_getThemeManagerIatSlot = reinterpret_cast<GetThemeManagerFn*>(fnAddr + 0x24 + disp32);

        if (!HookRegistry::RegisterHook(
                Id(),
                "getClassIcon.fallback",
                fnAddr,
                reinterpret_cast<void*>(&DetourGetClassIcon),
                g_getClassIconHook,
                HookPolicy::Chainable)) {
            res.status = ModHealthStatus::Failed;
            res.detail = "HookRegistry::RegisterHook failed";
            return res;
        }

        res.installedHooks = 1;
        res.status = ModHealthStatus::Active;
        res.detail = "Command icon fallback active (studioonemodframework.core.retained)";
        return res;
    }

    void OnStateChanged(const StateSnapshot& state) override {
        const bool on = state.GetBool("somf_master_enabled", true);
        g_enabled.store(on, std::memory_order_release);
        HookRegistry::SetModHooksEnabled(Id(), on);
    }
};

} // namespace

} // namespace somf::core

SOMF_REGISTER_MOD(somf::core::CmdIconBridgeMod)
