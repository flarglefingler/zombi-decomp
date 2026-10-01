#pragma once

#include "abi/handles.h"

// TeXTs::DialogSDK: the exe's text service (TeXTs::DialogSDK_Implementation, vtable 0xC9D4D8), which
// the DLL asks the registry for (g_TeXTs_DialogSDK_Interface) and reads every localised string
// through; the TXT_* natives of the function table aren't used by the DLL. The gamecode's TextGet
// (0x10010D10, rabbids::StringStruct) goes: vt+0x20 (0x6E2680: text file #txtRank of a TXT
// modifier), vt+0x30 / +0x2C (0x6E2950: the file's entry whose rank field is txdRank, its sub-entry
// `sub`), vt+0x34 (0x6E27A0: the entry's lines), vt+0x4C (0x6E2430: a line's string in the current
// language). docs/player.md, Crouch (the prompt).
namespace TeXTs {

class DialogSDK {
public:
    // [I] The chain above in one call (its untraced parts: docs/deviations.md T36): the string of entry
    // `txdRank` (sub-entry `sub`, −1 none) of text file `txtRank` of a TXT modifier (component class
    // 8) in the current language, UTF-8 instead of the exe's wchar_t; null when there's none.
    virtual const char* zd_LineGet(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) = 0;
    // vt+0x3C (0x6E27E0, after vt+0x20 and vt+0x30 / +0x2C as above): the entry's +0x3C, its
    // mu16_User0 (0x70A190; 1 marks a message), found again by its id (0x709E40); 0xFFFFFFFF when
    // there's no entry. [I] One call, as zd_LineGet.
    virtual u32 zd_EntryUser0Get(zd_MDF* txt, i32 txtRank, i32 txdRank, i32 sub) = 0;

protected:
    ~DialogSDK() = default;
};

}  // namespace TeXTs
