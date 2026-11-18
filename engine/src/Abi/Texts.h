#pragma once

#include "Abi/Handles.h"

// Texts: TeXTs::DialogSDK (with TextCursor, its cursor on a text file).
// TeXTs::DialogSDK: the exe's text service (TeXTs::DialogSDK_Implementation, vtable 0xC9D4D8), which
// the DLL asks the registry for (g_TeXTs_DialogSDK_Interface) and reads every localised string
// through; the TXT_* natives of the function table aren't used by the DLL. The gamecode's TextGet
// (0x10010D10, rabbids::StringStruct) goes: vt+0x20 (0x6E2680: text file #txtRank of a TXT
// modifier), vt+0x30 / +0x2C (0x6E2950: the file's entry whose rank field is txdRank, its sub-entry
// `sub`), vt+0x34 (0x6E27A0: the entry's lines), vt+0x4C (0x6E2430: a line's string in the current
// language). docs/player.md, Crouch (the prompt).
namespace TeXTs {

// The service's cursor on a text file (the exe's 0x24 bytes, which vt+0x20 fills and vt+0x2C / +0x30
// move: +0 the current entry's id, +8 the file's entry count, +0xC the rank looked for, +0x10 the
// sub-entry, +0x14 the file, +0x18 / +0x1C the entry and sub-entry, +0x20 the TXT modifier). The
// gamecode keeps it (a rabbids::Dialog's entries) and reads its count (the dialogue manager's random
// pick); [I] the rest is the engine's.
struct TextCursor {
    u32 entry = 0xFFFFFFFF;    // +0x00 (DAT_00D93604: none)
    u32 count = 0;             // +0x08: the file's entries (its +0x1C)
    i32 txdRank = 0;           // +0x0C
    i32 sub = -1;              // +0x10
    const void* file = nullptr;  // +0x14
    MDF* txt = nullptr;     // +0x20
};

class DialogSDK {
public:
    // [I] The chain above in one call (its untraced parts: docs/deviations.md T36): the string of entry
    // `txdRank` (sub-entry `sub`, −1 none) of text file `txtRank` of a TXT modifier (component class
    // 8) in the current language, UTF-8 instead of the exe's wchar_t; null when there's none.
    virtual const char* lineGet(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) = 0;

    // vt+0x3C (0x6E27E0, after vt+0x20 and vt+0x30 / +0x2C as above): the entry's +0x3C, its
    // mu16_User0 (0x70A190; 1 marks a message), found again by its id (0x709E40); 0xFFFFFFFF when
    // there's no entry. [I] One call, as lineGet.
    virtual u32 entryUser0Get(MDF* txt, i32 txtRank, i32 txdRank, i32 sub) = 0;

    // --- The dialogues' calls (rabbids::DialogManager, docs/gameplay/flow/dialogues.md), in the
    // vtable's order ---
    // vt+0x10 (0x6E22B0) / vt+0x18 (0x6E22C0): the audio language (DAT_00DA7650, the voices') and the
    // text language (DAT_00DA7658; 0x1A Japanese)
    virtual i32 audioLanguageGet() = 0;
    virtual i32 textLanguageGet() = 0;

    // Host equivalent of the universe's language writes (+0x1104/+0x1100,
    // 0x101AB1D0); LyN's two global language selectors feed vt+0x10/+0x18.
    virtual void languagesSet(i32 audio, i32 text) = 0;

    // vt+0x20 (0x6E2680): the cursor on the TXT modifier's text file `rank` (0x70BFF0), at its entry of
    // rank 0 (0x6E2950); false without the file
    virtual bool fileGet(MDF* txt, i32 rank, TextCursor* cursor) = 0;

    // vt+0x24 (0x6E28C0): the TXT modifier's text file count (its +0x30)
    virtual u32 fileCountGet(MDF* txt) = 0;

    // vt+0x2C (0x6E2920) / vt+0x30 (0x6E28F0, `sub` −1): the cursor at the entry with that rank field,
    // or its sub-entry `sub` when it has that many (0x6E2950); false without the entry
    virtual bool entrySelect(TextCursor* cursor, i32 txdRank, i32 sub) = 0;

    // vt+0x34 (0x6E27A0 -> 0x7094C0 -> 0x709550): the cursor's entry's lines (the keys of its text
    // entries up to the first empty one) into `lines` (at most 4), their count
    virtual u32 entryLinesGet(const TextCursor* cursor, u32* lines) = 0;

    // vt+0x4C (0x6E2430): a line's string in the text language ("NotLoaded" without the line)
    virtual const char* lineTextGet(u32 line) = 0;

    // vt+0x50 (0x6E2350 -> 0x6A19B0): the value of the line's first attribute when that attribute is
    // "LYN_Output" (the speaker: "CB-DRC", "HP-SAFEHOUSE"...), null otherwise
    virtual const char* lineOutputGet(u32 line) = 0;

    // vt+0x5C (0x6E2380): the line's voice in the audio language (its +0x28 + language × 0x14), the sound
    // slib::ai plays; null for none (0 or −1)
    virtual const SLibSound* lineVoiceGet(u32 line) = 0;

protected:
    ~DialogSDK() = default;
};

}  // namespace TeXTs
