#pragma once

#include "Abi/Handles.h"

// The MATANIM_* natives of the AI function table (Abi/AiFunctionTable.h): material animation
// instances (K3D/MaterialAnimation/material_anim.h) of a visual modifier's render instance. An instance is the i64 the
// gamecode holds (its address; 0 none). The sets go through the render list (K3D/MaterialAnimation/material_anim_commands.h),
// the gets read at once. Argument types are the DLL's pushes (docs/formats/material.md, Material
// animation instances).
namespace LyN::Script {
class Registry;
}

namespace LyN::K3D {

// 620 (0x7D5460 -> the modifier's vt+0x58, its render instance -> 0x4D0B30): the instance of the .mat
// entry `sub`, made when there's none registered; 0 when no element takes the entry
i64 MATANIM_CreateInstanceAnim(MDF* visual, i64 sub);
i64 MATANIM_CreateInstanceAnimSpec(MDF* visual, i64 sub, const MaterialRef* material);

// 621 (0x7D5A60 -> 0x499C30): the class's float parameter of a layer (SplashRabbids: 0x1C the clock,
// 0x1D the threshold, 0x1E the opacity, 0x1F / 0x20 the scroll), -1 without an instance
f32 MATANIM_GetFloat(i64 inst, i64 level, i64 param);

// 622 (0x7D5BC0 -> 0x499D00): 0x10000001 the layer active (1) or not (0), 0x10000002 the layer
// count, else the class's integer parameter; -1 without an instance
i64 MATANIM_GetInt(i64 inst, i64 level, i64 param);

// 625 (0x7D6E30: the render list's command 4 -> 0x4997B0): a layer's (level -1: every layer's) float
// parameter
void MATANIM_SetFloat(i64 inst, i64 level, i64 param, f32 value);

// 627 (0x7D6C20): command 6 -> 0x4EAEC0 -> 0x4996D0, the layer's
// vt+0x74 four-float parameter (SkyMat 0x4D61F0 among others).
void MATANIM_SetFloat4(i64 inst, i64 level, i64 param, f32 x, f32 y, f32 z, f32 w);

// 628 (0x7D7000: command 7 -> 0x499850): 0x10000001 switches a layer (every layer for level -1) on
// (value non-zero) or off, else the class's integer parameter. The DLL pushes the level and the value
// as 32-bit (0x1027B5E7, 0x10010F57)
void MATANIM_SetInt(i64 inst, i32 level, i64 param, i32 value);

// 2699 (0x7D5880 -> 0x4D2610): the group (+0x14) of level `level` of the instance entry `sub` would
// have, 0 for none
i64 MATANIM_CustomBitsGet(MDF* visual, i64 sub, i64 level);

// 2720 (0x7D5840 -> 0x4D2710): the group of the instance's level `level`, 0 past the last
i64 MATANIM_CustomBitsGetInst(MDF* visual, i64 inst, i64 level);
i64 MATANIM_TestType(i64 inst, i64 level, const char* typeName);  // 2704

// 2706 (0x7D4EA0 -> 0x7D4910: the render list's command 12, its own copy of the description (0x76D8C0)
// with the rank and attach at +0x88 / +0x8C, 32-bit -> 0x4EAF80 -> 0x499A30): a projection added to
// a layer, which only a Projector layer takes (K3D/MaterialAnimation/material_anim_projector.h, 0x4FD980). The DLL pushes
// the attach as 64-bit (0x1027A07F); the native reads its low 32 bits
void MATANIM_AddProjDesc(i64 inst, i64 level, const TextureProjectorDesc* desc, i64 rank, u64 attach);

// 2485 (0x829D80): nothing. On PC the native is an empty function (the one EVE_Skip shares); its
// script entry (0x7D4AD0) reads the nine arguments the DLL's one call pushes (Shape_Manager
// 0x10274020) and calls it
void MATANIM_AddHole(i64 inst, i64 level, i32 owner, const Gear::Vec3* direction, const Gear::Vec3* position, f32 size,
                     i64 a, i64 b, i32 c);

// MATANIM_CreateInstanceAnim, MATANIM_SetFloat and MATANIM_SetFloat4's stack wrappers, which the
// visual component's interface 3 registers for the scripts (0x7D7630: 0x00AB0003, 0x00AE0003,
// 0x00B00003); an instance is an even handle there (scr::Environment, T108)
void matAnimScrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::K3D
