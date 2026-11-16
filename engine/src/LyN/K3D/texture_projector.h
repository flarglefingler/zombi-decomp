#pragma once

#include "Abi/TextureProjector.h"
#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"

// A texture projector (the K3D item 0x522330, 0x160 bytes, vtable 0xC6F860, type 0x8000000): a
// texture projected along its Z axis onto whatever the G-buffer holds inside its box, painted into
// the albedo and the light parameters after the CrackDirt decals (Render/Metal's texture projection
// pass, core/textureProjection.metal). docs/gameplay/gore.md 6.3.
namespace LyN::K3D {

// A description's matrix, as the projector manager's fill (0x523F20) and the Projector material's
// AddProjDesc (0x4FD980) make it: the explicit one (+0x44) when its +0x80 isn't 0, else Z the
// normalised direction (zero when it's zero), Y up (0, 0, 1) made orthogonal (0xB63390), turned by
// the roll about Z (0xB63EA0), at the origin. Rows X, Y, Z, T (the game's layout, core::Mat4's storage).
Gear::Mat4 projectorMatrix(const TextureProjectorDesc& desc);

struct TextureProjector {
    i32 id = -1;
    Gear::Mat4 matrix;            // +0x20..+0x5C: X, Y, Z (the direction) and the origin
    u32 texture = 0;              // +0x90
    f32 halfWidth = 0.5f, halfHeight = 0.5f;  // +0xDC, +0xE0
    f32 nearPlane = 0, farPlane = 10;         // +0xE4, +0xE8 (the constructor's 0, 10)
    f32 alpha = 1;                // +0xEC
    f32 fadeFraction = 0.5f;      // +0xF0
    f32 lifetime = 0, fadeTime = 0;  // +0xF4, +0xF8
    f32 created = 0;              // +0xFC: the render's clock at its creation

    // +0x100..+0x108: the light parameters it paints (the pass's f4_LightParam: x, y × 0.01, z),
    // the constructor's (0x522330) 0, 40, 0
    f32 lightParams[3] = {0, 40, 0};
    u8 spotAttenuation = 0, spotId = 0;  // +0x10C, +0x10D

    // +0x9C (0x522920): world to texture, in the DLL's rows (a row vector times it): the inverse
    // of the matrix, the box's off-centre orthographic projection (0xB63A40: x / hw, y / hh, (z -
    // near) / (far - near)) and the bias u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z - 1
    Gear::Mat4 worldToTexture;
    LyN::K3D::SectorList sectors;      // where it's registered (0x523970), never again

    // 0x523F20: filled from a description: its matrix (an explicit one, or Z the normalised
    // direction, Y up (0, 0, 1) made orthogonal (0xB63390), turned by the roll about Z (0xB63EA0),
    // at the origin), its texture, the half sizes and the rest; then 0x5233D0's volume (0x522860)
    // and texture matrix (0x522920).
    void fill(const TextureProjectorDesc& desc);

    // 0x522920
    void textureMatrixBuild();

    // The box (−hw, −hh, near)..(hw, hh, far) in its frame (0x522860), as a world box for the
    // sectors' queries (0x4A2EC0)
    WorldBox worldBox() const;
};

}  // namespace LyN::K3D
