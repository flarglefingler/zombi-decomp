#pragma once

#include <string>

#include "Abi/handles.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::StringStruct (hash 0xFC3E4161, size 0x14, registration 0x1003ABA0): a localised text
// named by its owner object's text modifier and two ranks (m_String_TxtOwner +0, an object
// reference; m_String_TxtRank +8, the owner's text file; m_String_TxdRank +0xC, the file's entry;
// m_String_TxdSubRank +0x10, a sub-entry, −1 none). The interactive templates' prompts are ones.
namespace rabbids {

struct StringStruct {
    StringStruct() = default;

    // The struct field `name` of a reflected instance
    StringStruct(const reflx::View& values, const char* name);

    u32 owner = 0;      // +0: the owner object's key (InteractiveText.obj for the prompts)
    i32 txtRank = 0;    // +8
    i32 txdRank = -1;   // +0xC
    i32 subRank = -1;   // +0x10

    // TextGet (0x10010D10): the text through TeXTs::DialogSDK (the owner's text modifier, class 8,
    // OBJ_MDFGet), L"MISSING OASIS ID" for a rank of −1; empty without an owner, a modifier or a
    // line. [I] The owner is resolved through ai::EngineInterface's stand-in (docs/deviations.md T9).
    std::string text() const;

    // TextGet with the owner object itself (an application's own object, +0x1C)
    static std::string textOf(OBJ* owner, i32 txtRank, i32 txdRank, i32 subRank);

    // 0x10010C50: its text entry's +0x3C (TeXTs::DialogSDK vt+0x3C, mu16_User0: 1 for the prompts
    // that are messages, "Locked Door"...), through the same chain as text(); 0 without an owner
    // or a text modifier, 0xFFFFFFFF without an entry
    u32 user0() const;
};

}  // namespace rabbids
