#include "inline_hook.h"

#include <cstring>
#include <windows.h>

namespace fsa {

namespace {

void WriteAbsoluteJump(uint8_t* dst, uint64_t address) noexcept {
    // jmp qword ptr [rip + 0] ; dq address
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    std::memcpy(dst + 6, &address, sizeof(address));
}

} // namespace

InlineHook::~InlineHook() {
    Uninstall();
}

bool InlineHook::Install(void* target, void* detour, const uint8_t* expectedPrologue, size_t expectedLen) {
    if (installed_ || !target || !detour || !expectedPrologue ||
        expectedLen < kMinPatchSize || expectedLen > kMaxPatchSize) {
        return false;
    }

    if (std::memcmp(target, expectedPrologue, expectedLen) != 0) {
        return false;
    }

    auto* tramp = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) {
        return false;
    }

    std::memcpy(originalBytes_, target, expectedLen);
    std::memcpy(tramp, originalBytes_, expectedLen);
    WriteAbsoluteJump(tramp + expectedLen, reinterpret_cast<uint64_t>(target) + expectedLen);
    FlushInstructionCache(GetCurrentProcess(), tramp, expectedLen + kMinPatchSize);

    DWORD oldProtect = 0;
    if (!VirtualProtect(target, expectedLen, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return false;
    }

    auto* targetBytes = static_cast<uint8_t*>(target);
    WriteAbsoluteJump(targetBytes, reinterpret_cast<uint64_t>(detour));
    if (expectedLen > kMinPatchSize) {
        std::memset(targetBytes + kMinPatchSize, 0x90, expectedLen - kMinPatchSize);
    }

    DWORD ignoredProtect = 0;
    VirtualProtect(target, expectedLen, oldProtect, &ignoredProtect);
    FlushInstructionCache(GetCurrentProcess(), target, expectedLen);

    target_ = target;
    trampoline_ = tramp;
    patchSize_ = expectedLen;
    installed_ = true;
    return true;
}

void InlineHook::Uninstall() {
    if (!installed_ || !target_ || patchSize_ == 0) {
        return;
    }

    DWORD oldProtect = 0;
    if (VirtualProtect(target_, patchSize_, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        std::memcpy(target_, originalBytes_, patchSize_);
        DWORD ignoredProtect = 0;
        VirtualProtect(target_, patchSize_, oldProtect, &ignoredProtect);
        FlushInstructionCache(GetCurrentProcess(), target_, patchSize_);
    }

    if (trampoline_) {
        VirtualFree(trampoline_, 0, MEM_RELEASE);
        trampoline_ = nullptr;
    }

    target_ = nullptr;
    patchSize_ = 0;
    installed_ = false;
}

} // namespace fsa
