#pragma once

#include "Abi/Handles.h"
#include "Abi/TextureProjector.h"
#include "Gear/Math/Math.h"

// MaterialAnimationProjector (header): the MATANIM_* natives of the AI function table, and the run-time part of a
// material animation instance's Projector layer.
//   The MATANIM_* functions   make and drive the instances (the sets go through the render list, the gets read
//                             at once) and register the script wrappers of three of them.
//   MatAnimProjectorDraw      what the renderer draws a Projector layer's projections with.
//   MatAnimProjector          the layer's projections (up to four slots) and their per-frame update.
// Was: material_anim_natives.h / material_anim_natives.cpp (the MATANIM_* natives) +
// material_anim_projector.h / material_anim_projector.cpp (MatAnimProjectorDraw, MatAnimProjector).
// Specified in docs/formats/material.md (Material animation instances, Projector) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

class VisualModifier;

}  // namespace LyN::K3D

namespace LyN::Script {

class Registry;

}  // namespace LyN::Script

namespace LyN::K3D {

// The MATANIM_* natives of the AI function table (Abi/AiFunctionTable.h): material animation
// instances (K3D/MaterialAnimation/MaterialAnimation.h) of a visual modifier's render instance. An instance is the i64 the
// gamecode holds (its address; 0 none). The sets go through the render list (K3D/MaterialAnimation/MaterialAnimation.h),
// the gets read at once. Argument types are the DLL's pushes (docs/formats/material.md, Material
// animation instances).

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
// a layer, which only a Projector layer takes (K3D/MaterialAnimation/MaterialAnimationProjector.h, 0x4FD980). The DLL pushes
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

// K3D_material_Projector's run-time part (vtable 0xC6E250): the projections a material animation
// instance's copy of a Projector layer is given (MATANIM_AddProjDesc, the render list's command 12;
// K3D/MaterialAnimation/MaterialAnimation.h) and its per-frame update. The class data (the textures, the colours, the
// lighting) is the parsed layer's (k3d::MaterialLayer::Projector). docs/formats/material.md,
// Projector; docs/gameplay/gore.md 7.2.
// What the renderer draws a Projector layer's projections with: the update's constants (0x4FE8D0,
// VS_MatConst c17: mat_worldToTexture1..4, f4_ProjDirection1..4) and the slots' textures, fades and
// depth-fade fractions (the draw setup 0x4FDDB0's samplers 0..3 and PS_MatConst c5..c7).
struct MatAnimProjectorDraw {
    static constexpr u32 kSlotCount = 4;  // the projections a layer keeps (USE_PROJ1..4)

    u32 count = 0;  // +0x90: USE_PROJ2..4 for 2..4
    i32 lastSlot = -1;  // (tools) the slot the last projection went into

    struct Slot {
        u32 texture = 0;  // +0x98: the .tex key (0: none, Internal/White)
        f32 distFadeFraction = 0;  // +0x9C
        f32 fade = 0;  // +0x124: f4_globalFade's component

        // +0x2E0 + 0x30 k: world to the projector's texture space, the columns 0..2 of T (one register
        // each: (x, y, z, 1) · column j is the texture coordinate j)
        f32 worldToTexture[3][4] = {};
        f32 direction[4] = {};  // +0x3A0 + 0x10 k: −(the projector's Z axis in the world), w −0
        Gear::Vec3 origin;  // (tools) the projector's origin in the world this frame
        i32 rank = -1;  // (tools) +0x120
        f32 boneOffset = 0;  // (tools) the origin's distance from the bone's world position
    } slots[kSlotCount];
};

class MatAnimProjector {
public:
    static constexpr int kMatrixFloats = 16;  // the floats of a 4 x 4 matrix (rows X, Y, Z, T)

    // vt+0x8C (0x4FD980): the projection into the next slot while fewer than four are used (+0x90
    // counts), else into the oldest (+0x94, which then moves on, modulo 4); the slot keeps the
    // texture (desc +0), the depth-fade fraction (+0x34), the fade (+0x30), the rank and the
    // projector's matrix (k3d::projectorMatrix) and box (the orthographic projection of (−w, −h, near)
    // .. (w, h, far), desc +0x20, +0x24, +0x38, +0x2C, 0xB63A40, times the bias u = 0.5x + 0.5,
    // v = 0.5y + 0.5, w = 2z − 1, 0x478AA0). With `attach` and a render instance (the instance's +0x10)
    // the matrix is taken into the space it follows: the bone's (the binding's buffer +0x58 [rank]
    // times its matrix +0x00, 0x4B0EE0) or for a negative rank the render instance's matrix (+0x20), by
    // its inverse (0x4B0A90). Returns the slot.
    i32 addProjDesc(const TextureProjectorDesc& desc, i32 rank, bool attach, const VisualModifier* renderInstance);

    // vt+0x1C (0x4FE8D0), once a frame: nothing without a projection (and without FORCE_PROJECTION,
    // `force`); else, with a render instance, each slot's world matrix W, the slot's matrix times the
    // bone's (+0x58 [rank]) and then the binding's matrix (or the render instance's for a negative
    // rank), f4_ProjDirection = −W's Z axis and mat_worldToTexture = the inverse of W (0x4B0A90) times
    // the slot's box and bias, uploaded as VS c17..c32 (0x5B0490)
    void update(bool force, const VisualModifier* renderInstance);

    // +0x90: GetInt 0xB0101 (0x4FD740)
    u32 count() const { return count_; }
    const MatAnimProjectorDraw& draw() const { return draw_; }

private:
    struct Slot {  // +0x98 + 0x90 k (the defaults' memset: zero)
        u32 texture = 0;  // +0x98
        f32 distFadeFraction = 0;  // +0x9C
        f32 matrix[kMatrixFloats] = {};  // +0xA0: the projector's matrix (rows X, Y, Z, T)
        f32 orthoBias[kMatrixFloats] = {};  // +0xE0
        i32 rank = 0;  // +0x120
        f32 fade = 0;  // +0x124
    };

    Slot slots_[MatAnimProjectorDraw::kSlotCount];
    u32 count_ = 0;  // +0x90
    u32 oldest_ = 0;  // +0x94
    MatAnimProjectorDraw draw_;
};

}  // namespace LyN::K3D
