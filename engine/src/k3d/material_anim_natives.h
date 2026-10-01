#pragma once

#include "abi/handles.h"

// The MATANIM_* natives of the AI function table (abi/ai_function_table.h): material animation
// instances (k3d/material_anim.h) of a visual modifier's render instance. An instance is the i64 the
// gamecode holds (its address; 0 none). The sets go through the render list (k3d/material_anim_commands.h),
// the gets read at once. Argument types are the DLL's pushes (docs/formats/material.md, Material
// animation instances).
namespace k3d {

// 620 (0x7D5460 -> the modifier's vt+0x58, its render instance -> 0x4D0B30): the instance of the .mat
// entry `sub`, made when there's none registered; 0 when no element takes the entry
i64 MATANIM_CreateInstanceAnim(zd_MDF* visual, i64 sub);
// 621 (0x7D5A60 -> 0x499C30): the class's float parameter of a layer (SplashRabbids: 0x1C the clock,
// 0x1D the threshold, 0x1E the opacity, 0x1F / 0x20 the scroll), -1 without an instance
f32 MATANIM_GetFloat(i64 inst, i64 level, i64 param);
// 622 (0x7D5BC0 -> 0x499D00): 0x10000001 the layer active (1) or not (0), 0x10000002 the layer
// count, else the class's integer parameter; -1 without an instance
i64 MATANIM_GetInt(i64 inst, i64 level, i64 param);
// 625 (0x7D6E30: the render list's command 4 -> 0x4997B0): a layer's (level -1: every layer's) float
// parameter
void MATANIM_SetFloat(i64 inst, i64 level, i64 param, f32 value);
// 628 (0x7D7000: command 7 -> 0x499850): 0x10000001 switches a layer (every layer for level -1) on
// (value non-zero) or off, else the class's integer parameter. The DLL pushes the level and the value
// as 32-bit (0x1027B5E7, 0x10010F57)
void MATANIM_SetInt(i64 inst, i32 level, i64 param, i32 value);
// 2699 (0x7D5880 -> 0x4D2610): the group (+0x14) of level `level` of the instance entry `sub` would
// have, 0 for none
i64 MATANIM_CustomBitsGet(zd_MDF* visual, i64 sub, i64 level);
// 2720 (0x7D5840 -> 0x4D2710): the group of the instance's level `level`, 0 past the last
i64 MATANIM_CustomBitsGetInst(zd_MDF* visual, i64 inst, i64 level);

}  // namespace k3d
