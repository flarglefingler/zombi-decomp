#pragma once

#include "Abi/TextureProjector.h"
#include "Gear/Math/Math.h"

// K3D_material_Projector's run-time part (vtable 0xC6E250): the projections a material animation
// instance's copy of a Projector layer is given (MATANIM_AddProjDesc, the render list's command 12;
// K3D/MaterialAnimation/material_anim.h) and its per-frame update. The class data (the textures, the colours, the
// lighting) is the parsed layer's (k3d::MaterialLayer::Projector). docs/formats/material.md,
// Projector; docs/gameplay/gore.md 7.2.
namespace LyN::K3D {

class VisualModifier;

// What the renderer draws a Projector layer's projections with: the update's constants (0x4FE8D0,
// VS_MatConst c17: mat_worldToTexture1..4, f4_ProjDirection1..4) and the slots' textures, fades and
// depth-fade fractions (the draw setup 0x4FDDB0's samplers 0..3 and PS_MatConst c5..c7).
struct MatAnimProjectorDraw {
    u32 count = 0;  // +0x90: USE_PROJ2..4 for 2..4
    i32 lastSlot = -1;  // (tools) the slot the last projection went into
    struct Slot {
        u32 texture = 0;              // +0x98: the .tex key (0: none, Internal/White)
        f32 distFadeFraction = 0;     // +0x9C
        f32 fade = 0;                 // +0x124: f4_globalFade's component

        // +0x2E0 + 0x30 k: world to the projector's texture space, the columns 0..2 of T (one register
        // each: (x, y, z, 1) · column j is the texture coordinate j)
        f32 worldToTexture[3][4] = {};
        f32 direction[4] = {};        // +0x3A0 + 0x10 k: −(the projector's Z axis in the world), w −0
        Gear::Vec3 origin;            // (tools) the projector's origin in the world this frame
        i32 rank = -1;                // (tools) +0x120
        f32 boneOffset = 0;           // (tools) the origin's distance from the bone's world position
    } slots[4];
};

class MatAnimProjector {
public:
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
    struct Slot {                    // +0x98 + 0x90 k (the defaults' memset: zero)
        u32 texture = 0;             // +0x98
        f32 distFadeFraction = 0;    // +0x9C
        f32 matrix[16] = {};         // +0xA0: the projector's matrix (rows X, Y, Z, T)
        f32 orthoBias[16] = {};      // +0xE0
        i32 rank = 0;                // +0x120
        f32 fade = 0;                // +0x124
    };

    Slot slots_[4];
    u32 count_ = 0;   // +0x90
    u32 oldest_ = 0;  // +0x94
    MatAnimProjectorDraw draw_;
};

}  // namespace LyN::K3D
