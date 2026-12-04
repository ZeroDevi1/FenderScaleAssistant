#include "somf/signature_resolver.h"

#include "somf/diagnostics.h"
#include "somf/hook_registry.h"

#include <cstring>

namespace somf {

namespace {

struct ParsedPattern {
    uint8_t bytes[128] = {};
    uint8_t mask[128] = {};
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

} // namespace

bool SignatureResolver::ParsePeModule(HMODULE module, PeModuleView& out) noexcept {
    out = {};
    if (!module) {
        return false;
    }
    auto* base = reinterpret_cast<uint8_t*>(module);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) {
        return false;
    }
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        return false;
    }

    out.module = module;
    out.base = base;
    out.imageSize = nt->OptionalHeader.SizeOfImage;

    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const size_t va = sec[i].VirtualAddress;
        size_t sz = sec[i].Misc.VirtualSize;
        if (sz == 0) {
            sz = sec[i].SizeOfRawData;
        }
        if (va >= out.imageSize || sz == 0) {
            continue;
        }
        if (va + sz > out.imageSize) {
            sz = out.imageSize - va;
        }
        if (!out.textStart && std::memcmp(sec[i].Name, ".text", 5) == 0) {
            out.textStart = base + va;
            out.textSize = sz;
        } else if (!out.rdataStart && std::memcmp(sec[i].Name, ".rdata", 6) == 0) {
            out.rdataStart = base + va;
            out.rdataSize = sz;
        }
    }
    return out.textStart != nullptr && out.textSize > 0;
}

uint8_t* SignatureResolver::ResolvePattern(const PeModuleView& pe, const BytePattern& spec) noexcept {
    ParsedPattern pat{};
    if (!spec.pattern || !CompilePattern(spec.pattern, pat) || !pe.textStart || pe.textSize < pat.len) {
        return nullptr;
    }

    const uintptr_t textStartRva = static_cast<uintptr_t>(pe.textStart - pe.base);
    if (spec.hintRva >= textStartRva &&
        spec.hintRva - textStartRva + pat.len <= pe.textSize) {
        uint8_t* candidate = pe.base + spec.hintRva;
        if (MatchesAt(candidate, pat)) {
            return candidate;
        }
        // 若该地址已被前序 Mod 挂载 Hook，使用其原始序言字节快照校验以支持 Chainable 多 Mod 协作
        uint8_t origBuf[128] = {};
        size_t origLen = 0;
        if (HookRegistry::ReadOriginalBytes(candidate, origBuf, sizeof(origBuf), origLen) &&
            origLen >= pat.len && MatchesAt(origBuf, pat)) {
            return candidate;
        }
    }

    // Tier 1.5: 检查已 Hook 目标的原始字节快照（覆盖跨版本非基线 RVA 下的多 Mod 链式挂载）
    struct SnapshotSearchCtx {
        const PeModuleView* pe;
        const ParsedPattern* pat;
        uint8_t* hit;
        size_t hitCount;
    } snapCtx{ &pe, &pat, nullptr, 0 };

    HookRegistry::ForEachHookedTarget(
        [](void* target, const uint8_t* origBytes, size_t origLen, void* rawCtx) {
            auto* c = static_cast<SnapshotSearchCtx*>(rawCtx);
            auto* addr = static_cast<uint8_t*>(target);
            if (addr < c->pe->textStart || addr >= c->pe->textStart + c->pe->textSize) {
                return;
            }
            if (origLen >= c->pat->len && MatchesAt(origBytes, *c->pat)) {
                c->hit = addr;
                ++c->hitCount;
            }
        },
        &snapCtx);
    if (snapCtx.hitCount == 1 && snapCtx.hit) {
        return snapCtx.hit;
    }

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
                Diagnostics::LogFormat("Signature '%s' ambiguous (>=2 hits in .text); rejected.",
                                       spec.name ? spec.name : "<unnamed>");
                return nullptr;
            }
        }
        scan = found + 1;
    }

    if (hitCount == 1 && uniqueHit) {
        Diagnostics::LogFormat("Signature '%s' resolved via AOB at RVA 0x%llX (baseline 0x%llX).",
                               spec.name ? spec.name : "<unnamed>",
                               static_cast<unsigned long long>(uniqueHit - pe.base),
                               static_cast<unsigned long long>(spec.hintRva));
        return const_cast<uint8_t*>(uniqueHit);
    }

    Diagnostics::LogFormat("Signature '%s' not found in .text.",
                           spec.name ? spec.name : "<unnamed>");
    return nullptr;
}

const uint8_t* SignatureResolver::FindPatternInWindow(
    const PeModuleView& pe,
    const uint8_t* windowStart,
    size_t windowSize,
    const char* patternStr) noexcept {
    ParsedPattern pat{};
    if (!patternStr || !CompilePattern(patternStr, pat) || !windowStart || !pe.textStart) {
        return nullptr;
    }
    const uint8_t* const textEnd = pe.textStart + pe.textSize;
    if (windowStart < pe.textStart || windowStart >= textEnd) {
        return nullptr;
    }
    const size_t avail = static_cast<size_t>(textEnd - windowStart);
    const size_t len = (windowSize < avail) ? windowSize : avail;
    if (len < pat.len) {
        return nullptr;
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
            return found;
        }
        scan = found + 1;
    }
    return nullptr;
}

AbiProbeResult SignatureResolver::VerifyAbiProbe(
    const PeModuleView& pe,
    const uint8_t* funcStart,
    const AbiOffsetProbe& probe) noexcept {
    AbiProbeResult res{};
    const char* probeName = probe.name ? probe.name : "<unnamed-probe>";
    if (!funcStart || !probe.pattern) {
        res.reason = std::string(probeName) + ": invalid arguments";
        return res;
    }

    const uint8_t* hit = FindPatternInWindow(pe, funcStart, probe.searchWindow, probe.pattern);
    if (!hit) {
        res.reason = std::string(probeName) + ": instruction pattern not found in function window";
        Diagnostics::LogFormat("ABI probe FAILED: %s", res.reason.c_str());
        return res;
    }

    res.matchAddr = hit;
    if (probe.operandSize == 0) {
        res.ok = true;
        res.extractedValue = probe.expectedValue;
        return res;
    }

    int64_t val = 0;
    if (probe.operandSize == 1) {
        if (probe.isSigned) {
            int8_t v = 0;
            std::memcpy(&v, hit + probe.operandOffset, 1);
            val = v;
        } else {
            uint8_t v = 0;
            std::memcpy(&v, hit + probe.operandOffset, 1);
            val = v;
        }
    } else if (probe.operandSize == 4) {
        if (probe.isSigned) {
            int32_t v = 0;
            std::memcpy(&v, hit + probe.operandOffset, 4);
            val = v;
        } else {
            uint32_t v = 0;
            std::memcpy(&v, hit + probe.operandOffset, 4);
            val = v;
        }
    } else {
        res.reason = std::string(probeName) + ": unsupported operandSize";
        return res;
    }

    res.extractedValue = val;
    if (probe.strictMatch) {
        if (val != probe.expectedValue) {
            char buf[160] = {};
            snprintf(buf, sizeof(buf), "%s: offset mismatch (got 0x%llX, expected 0x%llX)",
                     probeName,
                     static_cast<unsigned long long>(val),
                     static_cast<unsigned long long>(probe.expectedValue));
            res.reason = buf;
            Diagnostics::LogFormat("ABI probe FAILED: %s", res.reason.c_str());
            return res;
        }
    } else {
        if (val < probe.minValue || val > probe.maxValue) {
            char buf[160] = {};
            snprintf(buf, sizeof(buf), "%s: extracted offset 0x%llX out of range [0x%llX, 0x%llX]",
                     probeName,
                     static_cast<unsigned long long>(val),
                     static_cast<unsigned long long>(probe.minValue),
                     static_cast<unsigned long long>(probe.maxValue));
            res.reason = buf;
            Diagnostics::LogFormat("ABI probe FAILED: %s", res.reason.c_str());
            return res;
        }
    }

    res.ok = true;
    return res;
}

uintptr_t SignatureResolver::FindVtableByAdjacentSlots(
    const PeModuleView& pe,
    const void* slot0Fn,
    const void* slot1Fn,
    size_t slot0VtableOffset) noexcept {
    if (!pe.rdataStart || pe.rdataSize < slot0VtableOffset + 16 || !slot0Fn || !slot1Fn) {
        return 0;
    }
    const uintptr_t p0Target = reinterpret_cast<uintptr_t>(slot0Fn);
    const uintptr_t p1Target = reinterpret_cast<uintptr_t>(slot1Fn);
    const size_t startOff = (slot0VtableOffset + 7) & ~static_cast<size_t>(7);
    for (size_t off = startOff; off + 16 <= pe.rdataSize; off += 8) {
        uintptr_t p0 = 0;
        uintptr_t p1 = 0;
        std::memcpy(&p0, pe.rdataStart + off, sizeof(p0));
        std::memcpy(&p1, pe.rdataStart + off + 8, sizeof(p1));
        if (p0 == p0Target && p1 == p1Target) {
            return reinterpret_cast<uintptr_t>(pe.rdataStart + off - slot0VtableOffset);
        }
    }
    return 0;
}

void* SignatureResolver::FindRipSingletonByCallSite(
    const PeModuleView& pe,
    const uint8_t* targetFn,
    size_t minAgreeCount) noexcept {
    if (!pe.textStart || pe.textSize < 12 || !targetFn) {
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
            if (callTarget != targetFn) {
                continue;
            }
            int32_t leaDisp = 0;
            std::memcpy(&leaDisp, p + 3, sizeof(leaDisp));
            auto* singleton = const_cast<uint8_t*>(p + 7 + leaDisp);
            if (singleton < pe.base || singleton >= pe.base + pe.imageSize) {
                continue;
            }
            if (!resolved) {
                resolved = singleton;
                agreeCount = 1;
            } else if (resolved == singleton) {
                ++agreeCount;
            } else {
                Diagnostics::Log("FindRipSingletonByCallSite: conflicting call sites; rejecting.");
                return nullptr;
            }
        }
    }
    return (agreeCount >= minAgreeCount) ? resolved : nullptr;
}

} // namespace somf
