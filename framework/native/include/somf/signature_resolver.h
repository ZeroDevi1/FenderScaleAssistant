#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <windows.h>

namespace somf {

struct PeModuleView {
    HMODULE module = nullptr;
    uint8_t* base = nullptr;
    size_t imageSize = 0;
    const uint8_t* textStart = nullptr;
    size_t textSize = 0;
    const uint8_t* rdataStart = nullptr;
    size_t rdataSize = 0;
};

struct BytePattern {
    const char* name = nullptr;
    uintptr_t hintRva = 0;   // 基线版本 O(1) 快速路径 RVA（失配时回退至 .text 唯一 AOB 扫描）
    const char* pattern = nullptr; // 十六进制字节与 "??" 通配符
};

// ABI 契约探针：在函数体窗口内验证微模式，并可选提取指令操作数（结构体偏移 / 虚表槽位）
struct AbiOffsetProbe {
    const char* name = nullptr;
    const char* pattern = nullptr; // 含 "??" 通配符的局部机器码微模式
    size_t searchWindow = 0x800;   // 从目标函数入口起搜索的最大字节窗口
    size_t operandOffset = 0;      // 操作数在 pattern 内的字节起点（operandSize == 0 时仅做存在性校验）
    uint8_t operandSize = 0;       // 0=仅校验, 1=uint8/int8, 4=uint32/int32
    bool isSigned = false;
    int64_t expectedValue = 0;     // 期望的基线偏移值
    bool strictMatch = true;       // true: 必须等于 expectedValue；false: 允许在 [minVal, maxVal] 动态提取
    int64_t minValue = 0;
    int64_t maxValue = 0;
};

struct AbiProbeResult {
    bool ok = false;
    const uint8_t* matchAddr = nullptr;
    int64_t extractedValue = 0;
    std::string reason;
};

// AOB 签名解析 + ABI 偏移契约验证器
class SignatureResolver {
public:
    static bool ParsePeModule(HMODULE module, PeModuleView& out) noexcept;

    // 两级解析：优先校验 hintRva，失配则全 .text 段扫描（严格要求 hitCount == 1）
    static uint8_t* ResolvePattern(const PeModuleView& pe, const BytePattern& spec) noexcept;

    // 在指定函数体窗口内检查微模式是否存在
    static const uint8_t* FindPatternInWindow(
        const PeModuleView& pe,
        const uint8_t* windowStart,
        size_t windowSize,
        const char* patternStr) noexcept;

    // 执行 ABI 偏移契约探针（验证结构体偏移或动态提取偏移操作数）
    static AbiProbeResult VerifyAbiProbe(
        const PeModuleView& pe,
        const uint8_t* funcStart,
        const AbiOffsetProbe& probe) noexcept;

    // 在 .rdata 动态定位包含两个相邻虚函数指针的虚表基址
    static uintptr_t FindVtableByAdjacentSlots(
        const PeModuleView& pe,
        const void* slot0Fn,
        const void* slot1Fn,
        size_t slot0VtableOffset) noexcept;

    // 扫描 .text 中 lea rcx, [rip+disp32]; call targetFn，要求多处调用点一致指向同一全局单例
    static void* FindRipSingletonByCallSite(
        const PeModuleView& pe,
        const uint8_t* targetFn,
        size_t minAgreeCount = 2) noexcept;
};

} // namespace somf
