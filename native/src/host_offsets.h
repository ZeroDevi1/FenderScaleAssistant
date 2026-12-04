#pragma once

#include <cstddef>
#include <cstdint>

namespace fsa {

// 目标宿主版本：Windows x64 Studio Pro 8.2.0 Build 114903
// 注：VS_FIXEDFILEINFO 为 8.2.0.0，完整构建号存于 StringFileInfo\FileVersion
constexpr uint16_t kHostVersionMajor = 8;
constexpr uint16_t kHostVersionMinor = 2;
constexpr wchar_t kExpectedFileVersion[] = L"8.2.0.114903";

// 已在 Studio Pro.exe (SHA-256: 2dd8ee29...f198783c0) 实机与静态核对的 RVA
constexpr uintptr_t kRvaDrawGrid = 0x10D2650;          // PitchScaleModel::drawGrid
constexpr uintptr_t kRvaDrawGridSnapCheck = 0x10D28F2; // drawGrid 内部 snap 分支签名点
constexpr uintptr_t kRvaDrawKeyboard = 0x111EB10;      // KeyboardRenderer::draw
constexpr uintptr_t kRvaDrawKeySnapCheck = 0x11202EA;  // drawKey 内部 snap 标记分支签名点
constexpr uintptr_t kRvaDrawMusicBg = 0x10BC280;       // MusicTimeLine::drawBackground (vtable+0x158)
constexpr uintptr_t kRvaDrawVertGrid = 0x10E12A0;      // TimeLineView::drawVerticalGrid (vtable+0x160)
constexpr uintptr_t kRvaMusicTimeLineVtable = 0x1814B00;

// 对象字段偏移（来自 0x10BC280、0x10D2650、0x10E0F30、0x10E12A0、0x111EB10）
constexpr size_t kPitchScaleModelScaleOffset = 0xF8;   // MusicalScale* 指针
constexpr size_t kScaleRootNoteOffset = 0x38;          // int32_t rootNote
constexpr size_t kScaleMaskOffset = 0x3C;              // uint16_t 12-bit scale mask
constexpr size_t kScaleSnapOffset = 0x40;              // uint8_t snap (Snap to Scale)
constexpr size_t kScaleInScaleOnlyOffset = 0x41;       // uint8_t inScaleOnly (In Scale 折叠)
constexpr size_t kScaleShadowCopySize = 0x80;          // 栈上影子拷贝长度（覆盖至 0x7F）
constexpr size_t kKeyboardRootMarkFlagOffset = 0xF7;   // KeyboardRenderer 左侧根音条开关

// MusicTimeLine 52 字节调色板偏移（active/inactive/background/loop）
constexpr size_t kDrawContextPalettePtrOffset = 0x20;
constexpr size_t kMusicTimeLineActivePaletteOffset = 0x140;
constexpr size_t kMusicTimeLineInactivePaletteOffset = 0x174;
constexpr size_t kMusicTimeLineBackgroundPaletteOffset = 0x1A8;
constexpr size_t kMusicTimeLineActiveLoopPaletteOffset = 0x1DC;
constexpr size_t kMusicTimeLineInactiveLoopPaletteOffset = 0x210;
constexpr size_t kMusicTimeLinePaletteSize = 0x34;
constexpr size_t kPaletteBlackKeyColorOffset = 0x00;
constexpr size_t kPaletteWhiteKeyColorOffset = 0x04;
constexpr size_t kPaletteGridThickColorOffset = 0x0C;   // 拍线
constexpr size_t kPaletteGridThick2ColorOffset = 0x18;  // 小节线
constexpr size_t kPaletteGridNormalColorOffset = 0x24;  // 细分量化线

// 入口序言与内部 snap 分支签名，避免在宿主升级后误 Hook
inline constexpr uint8_t kSigDrawGridPrologue[14] = {
    0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x20,
    0x48, 0x89, 0x50, 0x10, 0x55, 0x56, 0x57,
};

inline constexpr uint8_t kSigDrawGridSnapCheck[14] = {
    0x41, 0x80, 0x79, 0x41, 0x00, 0x75, 0x34,
    0x41, 0x80, 0x79, 0x40, 0x00, 0x75, 0x2D,
};

inline constexpr uint8_t kSigDrawKeyboardPrologue[14] = {
    0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x48, 0x20,
    0x4C, 0x89, 0x40, 0x18, 0x55, 0x53, 0x56,
};

inline constexpr uint8_t kSigDrawKeySnapCheck[21] = {
    0x49, 0x8B, 0x06, 0x48, 0x8B, 0x88, 0xF8,
    0x00, 0x00, 0x00, 0x48, 0x85, 0xC9, 0x74,
    0x40, 0x80, 0x79, 0x40, 0x00, 0x74, 0x3A,
};

inline constexpr uint8_t kSigDrawMusicBgPrologue[15] = {
    0x48, 0x89, 0x5C, 0x24, 0x08,
    0x48, 0x89, 0x74, 0x24, 0x10,
    0x48, 0x89, 0x7C, 0x24, 0x18,
};

inline constexpr uint8_t kSigDrawVertGridPrologue[17] = {
    0x48, 0x89, 0x5C, 0x24, 0x08,
    0x57,
    0x48, 0x83, 0xEC, 0x20,
    0x48, 0x81, 0xC1, 0xE0, 0x00, 0x00, 0x00,
};

} // namespace fsa
