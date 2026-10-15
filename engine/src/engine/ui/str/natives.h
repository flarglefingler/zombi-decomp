#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "core/types.h"

namespace scr { class Registry; }

namespace str {

// AI table 1585, exe 0x6758F0 -> 0x517C30. The generic menu draws
// /FFFFFFFF/+ at its pointer (DLL 0x10009A60).
void STR_DisplayViewport_W(const char16_t* text, const core::Vec3* position,
                           i64 option, i64 viewport);
// AI table 1599, exe 0x6766C0 -> 0x517890; called at outgame init
// (DLL 0x102EEC20) with the m_Fonts visual's material.
void STR_MaterialSet(zd_MAT* material);

// The STR natives' stack wrappers, which 0x657520 registers for the scripts: display, delete,
// insert (text, integer, hexadecimal, float), the text's pointer, 3D, order and the font material
void zd_ScrRegister(scr::Registry& registry);

}  // namespace str
