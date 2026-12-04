#pragma once

#include <cstddef>
#include <cstdint>

namespace fsa {

// 基线宿主版本：Windows x64 Studio Pro 8.2.0 Build 114903
// 注：加载时不再硬性拦截宿主版本号，而是优先按基线 RVA 快速验证，
//     若宿主版本不同则自动在 .text 段执行全局唯一掩码字节码扫描（AOB），
//     并按功能组独立激活——任意字节码不匹配或存在歧义的功能组均安全跳过不注入。
constexpr wchar_t kBaselineFileVersion[] = L"8.2.0.114903";

struct BytePattern {
    const char* name;
    uintptr_t hintRva;     // 基线版本快速路径 RVA（越界或不匹配时自动回退至 .text 全段唯一扫描）
    const char* pattern;   // 十六进制字节与 "??" 通配符（仅通配 RIP 相对偏移与分支位移）
    size_t prologueBytes;  // InlineHook 入口复制字节数（非 Hook 辅助函数为 0）
};

// Studio Pro.exe 函数唯一字节码签名（内置关键结构体偏移校验，防止跨大版本结构错位）
inline constexpr BytePattern kPatDrawGrid = {
    "drawGrid", 0x10D2650,
    "48 8B C4 48 89 58 20 48 89 50 10 55 56 57 41 54 41 55 41 56 41 57 "
    "48 8D 68 B9 48 81 EC 00 01 00 00 0F 29 70 B8 0F 29 78 A8 "
    "41 8B D9 49 8B F0 4C 8B E2 4C 8B F1 48 8B 39 33 D2 FF 97 B0 00 00 00",
    14
};

inline constexpr BytePattern kPatDrawGridSnapCheck = {
    "drawGrid.snap", 0x10D28F2,
    "41 80 79 41 00 75 ?? 41 80 79 40 00 75 ??",
    0
};

inline constexpr BytePattern kPatDrawKeyboard = {
    "drawKeyboard", 0x111EB10,
    "48 8B C4 4C 89 48 20 4C 89 40 18 55 53 56 57 41 54 41 55 41 56 41 57 "
    "48 8D A8 08 F7 FF FF 48 81 EC B8 09 00 00 0F 29 70 A8 0F 29 78 98 "
    "44 0F 29 40 88 44 0F 29 88 78 FF FF FF 4D 8B F9 48 8B FA",
    14
};

inline constexpr BytePattern kPatDrawKeySnapCheck = {
    "drawKey.snap", 0x11202EA,
    "49 8B 06 48 8B 88 F8 00 00 00 48 85 C9 74 ?? 80 79 40 00 74 ??",
    0
};

inline constexpr BytePattern kPatDrawKeyLabel = {
    "drawKeyLabel", 0x111DD70,
    "48 8B C4 48 89 58 10 48 89 70 18 48 89 78 20 55 41 54 41 55 41 56 41 57 "
    "48 8D 68 A1 48 81 EC A0 00 00 00 0F 29 70 C8 "
    "4D 8B F1 49 8B F0 4C 8B EA 4C 8B E1 0F 57 C0 66 0F 7F 45 E7",
    0
};

inline constexpr BytePattern kPatDegreeToString = {
    "degreeToString", 0x1256E90,
    "48 89 5C 24 10 48 89 4C 24 08 57 48 83 EC 30 44 8B CA 48 8B D9 "
    "C7 44 24 20 00 00 00 00 B8 AB AA AA 2A F7 EA D1 FA 44 8B C2 41 C1 E8 1F 41 03 D0",
    0
};

inline constexpr BytePattern kPatDrawMusicBg = {
    "drawMusicBg", 0x10BC280,
    "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 74 24 20 55 48 8B EC 48 83 EC 60 "
    "48 8B FA 48 8B F1 48 8B 0A 48 8B 01 4C 8B 48 78 48 8B 42 20 "
    "44 8B 00 45 33 F6 44 89 75 E0 C7 45 E4 00 00 00",
    15
};

inline constexpr BytePattern kPatDrawVertGrid = {
    "drawVertGrid", 0x10E12A0,
    "48 89 5C 24 08 57 48 83 EC 20 48 81 C1 E0 00 00 00 48 8B DA 48 8B 01 FF 50 18 "
    "33 D2 48 8D 78 40 48 8B 40 40 48 8B CF FF 90 98 00 00 00 "
    "48 85 C0 75 0E 48 8B 07 33 D2 48 8B CF FF 90 98 00 00 00",
    17
};

inline constexpr BytePattern kPatComputeNoteColors = {
    "computeNoteColors", 0x10F1010,
    "48 8B C4 55 53 56 57 41 55 41 56 41 57 48 8D 68 A9 48 81 EC F0 00 00 00 "
    "0F 29 70 B8 48 8B F1 0F 29 78 A8 48 8D 0D ?? ?? ?? ?? "
    "44 0F 29 48 88 4D 8B F9 44 0F 29 98 68 FF FF FF 4D 8B F0",
    17
};

inline constexpr BytePattern kPatEditorChordsUpdate = {
    "editorChordsUpdate", 0x105BBF0,
    "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 30 48 8B F9 "
    "F6 81 A8 01 00 00 01 74 19 48 8B 89 88 01 00 00 48 8B 01 FF 50 18 "
    "33 DB 8B F3 84 C0 40 0F 94 C6 EB 17 48 8B 89 98 01 00 00 48 8B 01 FF 50",
    15
};

inline constexpr BytePattern kPatPlugInEditorCreateView = {
    "plugInEditorCreateView", 0x0CD00C0,
    "48 89 5C 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9 48 81 EC C0 00 00 00 "
    "4D 8B E9 4D 8B E0 48 8B FA 4C 8B F9 45 33 F6 41 8B DE 89 5D 97 "
    "48 8D B1 78 FF FF FF 44 38 B6 C9 01 00 00",
    16
};

inline constexpr BytePattern kPatDeviceMgrRestore = {
    "deviceMgrRestore", 0x091C7C0,
    "48 89 54 24 10 55 53 56 57 41 54 41 55 41 56 41 57 48 8D AC 24 28 FF FF FF 48 81 EC D8 01 00 00 "
    "4C 8B FA 4C 8B F1 33 DB 44 8B E3 89 5C 24 20 48 8D B9 18 02 00 00 48 89 7D 68 44 0F B6 2F",
    17
};

inline constexpr BytePattern kPatDeviceMgrFollow = {
    "deviceMgrFollow", 0x091E8A0,
    "48 89 5C 24 08 55 56 57 41 54 41 55 41 56 41 57 48 8D 6C 24 D9 48 81 EC F0 00 00 00 "
    "48 8B DA 4C 8B F9 45 33 F6 F6 42 38 01 0F 85 ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "48 8B F0 48 85 C0 74 0C 4C 39 B0 98",
    16
};

inline constexpr BytePattern kPatUpdateCursorColor = {
    "updateCursorColor", 0x1045D20,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 40 "
    "48 8B D9 48 8B 41 50 48 8B 88 E8 02 00 00 48 83 BB 00 01 00 00 00 "
    "0F 84 ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 FF 90 A8 00",
    15
};

inline constexpr BytePattern kPatCursorSpriteSetColor = {
    "cursorSpriteSetColor", 0x1482910,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 "
    "4C 8B F2 48 8B D9 48 8B 49 38 48 85 C9 0F 84 ?? ?? ?? ?? "
    "48 8B 01 FF 50 28 48 8D 78 F0 33 ED 48 85 C0 48 0F 44 FD",
    0
};

inline constexpr BytePattern kPatTransportParamChanged = {
    "transportParamChanged", 0xD47690,
    "48 8B C4 48 89 58 08 48 89 70 20 55 57 41 54 41 56 41 57 48 8D 68 A1 48 81 EC A0 00 00 00 "
    "0F 29 70 C8 0F 29 78 B8 44 0F 29 40 A8 48 8B F2 4C 8B F1 45 33 E4 "
    "48 8B 02 48 8B CA FF 50 78 83 C0 96",
    15
};

// cclgui.dll 辅助函数唯一字节码签名（WindowManager 与 PopupFrameItem 均动态解析，零数据 RVA）
inline constexpr BytePattern kPatCclGuiSetPinned = {
    "cclgui.setPinned", 0x25FA10,
    "40 53 48 83 EC 30 0F B6 DA 48 8B 01 FF 90 F0 00 00 00 48 85 C0 74 ?? "
    "48 8D 48 30 48 8B 01 4C 8B 88 B8 00 00 00 B8 01 00 00 00 66 89 44 24 20 48 89 5C 24 28",
    0
};

inline constexpr BytePattern kPatCclGuiFindDetachedFrame = {
    "cclgui.findDetachedFrame", 0x265FD0,
    "48 89 5C 24 08 57 48 83 EC 20 48 85 C9 0F 84 ?? ?? ?? ?? "
    "48 8B 99 B0 00 00 00 33 FF 48 85 DB 48 8D 4B D0 48 0F 44 CF "
    "48 85 C9 0F 84 ?? ?? ?? ?? 48 8B 01 48 8D 15 ?? ?? ?? ?? FF 50 30",
    0
};

inline constexpr BytePattern kPatCclGuiGetActiveWindow = {
    "cclgui.getActiveWindow", 0x3BEC90,
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 20 33 FF 48 8D 71 48 "
    "66 0F 1F 44 00 00 48 8B 1E 48 85 DB 74 ?? 0F 1F 84 00 00 00 00 00 "
    "48 8B 2B 48 8B 5B 08 48 8D 8D 60 01 00 00",
    0
};

// cclgui PopupFrameItem 偏移
constexpr size_t kPopupFrameFlagsOffset = 0x14C;
constexpr uint8_t kPopupFramePinnableBit = 0x10;
constexpr size_t kPopupFrameIsPinnedVtableOffset = 0xE8;

// PlugInEditorController & CCL ClassInfo 偏移
constexpr size_t kPlugInEditorThisAdjust = 0x88;      // createEditorView 入口 rcx = ctrl + 0x88
constexpr size_t kPlugInEditorDeviceOffset = 0x1C0;   // Device* (MusicDevice / AudioEffect / MusicEffect)
constexpr size_t kObjectGetClassInfoVtableOffset = 0x20;
constexpr size_t kClassInfoParentOffset = 0x08;
constexpr size_t kClassInfoNameOffset = 0x18;

// 对象字段偏移（均与上方字节码签名互相印证）
constexpr size_t kPitchScaleModelOrientationOffset = 0x40; // int32_t (0=垂直钢琴卷帘)
constexpr size_t kPitchScaleModelRowScaleOffset = 0x58;    // double (rowHeight ≈ 1.0 / val)
constexpr size_t kPitchScaleModelScaleOffset = 0xF8;       // MusicalScale* 指针
constexpr size_t kPitchScaleModelGetCountVtableOffset = 0xA8;
constexpr size_t kPitchScaleModelGetPitchAtVtableOffset = 0xB0;
constexpr size_t kScaleRootNoteOffset = 0x38;              // int32_t rootNote
constexpr size_t kScaleMaskOffset = 0x3C;                  // uint16_t 12-bit scale mask
constexpr size_t kScaleSnapOffset = 0x40;                  // uint8_t snap (Snap to Scale)
constexpr size_t kScaleInScaleOnlyOffset = 0x41;           // uint8_t inScaleOnly (In Scale 折叠)
constexpr size_t kScaleShadowCopySize = 0x80;              // 栈上影子拷贝长度（覆盖至 0x7F）
constexpr size_t kKeyboardFontOffset = 0x88;               // KeyboardRenderer 内嵌 Font 结构（0x38 字节）
constexpr size_t kKeyboardFontSizeOffset = 0x98;           // float fontSize
constexpr size_t kKeyboardMinFontSizeOffset = 0xE0;        // float minFontSize
constexpr size_t kKeyboardViewModeOffset = 0xF0;           // int32_t (0=钢琴键盘, 1=折叠列表)
constexpr size_t kKeyboardRootMarkFlagOffset = 0xF7;       // KeyboardRenderer 左侧根音条开关
constexpr size_t kKeyboardGetKeyRectVtableOffset = 0x98;   // getKeyRect(&rect, pitch, pitchScaleModel, bounds)

// MusicTimeLine 虚表内 drawBackground 槽位偏移（drawVerticalGrid 紧随其后 +0x160）
constexpr size_t kMusicTimeLineDrawBgVtableOffset = 0x158;

// MusicEventRenderer / NoteEvent 偏移
constexpr size_t kMusicEventRendererScaleModelOffset = 0x100; // PitchScaleModel*
constexpr size_t kNoteEventFlagsOffset = 0x48;                // uint32_t (bit 0=selected, 0x1000=muted)
constexpr size_t kNoteEventPitchOffset = 0x60;                // int32_t midiPitch
constexpr uint32_t kNoteFlagSelected = 0x1u;
constexpr uint32_t kNoteFlagMuted = 0x1000u;

// EditorChords 字段偏移
constexpr size_t kEditorChordsCursorBufOffset = 0x188;        // IStringBuffer* cursorChord
constexpr size_t kEditorChordsCursorPtrOffset = 0x190;        // const wchar_t* cursorChord
constexpr size_t kStringBufIsEmptyVtableOffset = 0x18;
constexpr size_t kStringBufGetPtrVtableOffset = 0xA8;
constexpr size_t kStringBufSetTextVtableOffset = 0xC8;
constexpr uint32_t kStringEncodingAscii = 0x41534349u;        // 'ASCI'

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

// TimeLineView 播放线（CursorSprite）偏移
constexpr size_t kTimeLineViewHostContextOffset = 0x50;
constexpr size_t kHostContextRecorderOffset = 0x2E8;
constexpr size_t kRecorderIsRecordingVtableOffset = 0xA8;
constexpr size_t kTimeLineViewCursorSpriteOffset = 0x100;

// Transport 控制器偏移与虚表槽位
constexpr size_t kTransportObserverTransportOffset = 0x140; // ITransport* 指针
constexpr uint32_t kParamTagTempo = 0x7E;
constexpr uint32_t kParamTagTapTempo = 0x7F;
constexpr size_t kComAddRefVtableOffset = 0x08;
constexpr size_t kComReleaseVtableOffset = 0x10;
constexpr size_t kParamGetTagVtableOffset = 0x78;
constexpr size_t kTransportIsPlayingVtableOffset = 0x28;
constexpr size_t kTransportLocateVtableOffset = 0x30;
constexpr size_t kTransportGetTimeScaleVtableOffset = 0x1B8;
constexpr size_t kTransportGetPositionVtableOffset = 0x1C0;
constexpr int32_t kTimeFormatMusical = 2; // 音乐拍子（Quarter Notes / Bar.Beat）

} // namespace fsa
