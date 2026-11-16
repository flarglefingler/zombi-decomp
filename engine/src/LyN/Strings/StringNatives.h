#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

namespace LyN::Script {
class Registry;
}

namespace LyN::Strings {

// AI table 1585, exe 0x6758F0 -> 0x517C30: a numbered entry on that viewport; `option` is its time in
// seconds (a float's bits: the generic menu's pointer /FFFFFFFF/+, DLL 0x10009A60, passes 1e-5, so it
// is drawn for one frame; Exec_DisplayText its m_timedisplay). Returns the entry's number (−1 for a
// null text or a full store), which STR_InsText_W and STR_Del take.
i64 STR_DisplayViewport_W(const char16_t* text, const Gear::Vec3* position, i64 option, i64 viewport);

// AI table 1597, exe 0x6764D0 -> 0x517690: `text` inserted into that entry at a visible-character
// position (negative: appended); nothing for a number that isn't displayed
void STR_InsText_W(i64 index, i64 position, const char16_t* text);

// AI table 1599, exe 0x6766C0 -> 0x517890; called at outgame init
// (DLL 0x102EEC20) with the m_Fonts visual's material.
void STR_MaterialSet(MAT* material);

// The STR natives' stack wrappers, which 0x657520 registers for the scripts: display, delete,
// insert (text, integer, hexadecimal, float), the text's pointer, 3D, order and the font material
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Strings
