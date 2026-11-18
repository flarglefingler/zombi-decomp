#pragma once

#include "Gear/Math/Math.h"

// TextureProjector: TextureProjectorDesc (a projector's description) and K3D_TextureProjectorManager.
// The texture projectors (docs/gameplay/gore.md 6.3): decals laid on walls and floors, painted into
// the G-buffer after the CrackDirt decals. The exe's K3D_TextureProjectorManager (constructor
// 0x5233F0, vtable 0xC6F8DC, the name string 0xC6F894), which the engine registers under the name
// "Interface" (0x609110) and the DLL keeps in 0x1039A0B4 (its start asks for "Interface",
// 0x1000C607). Slots are the original's; the names are ours because the methods' own aren't known.

// A projector's description (0x88 bytes; its constructor 0x523560, the DLL's copy 0x1011F710), with
// the constructor's defaults.
struct TextureProjectorDesc {
    u32 texture = 0;              // +0x00: the .tex key (+0x04 empty)
    u32 textureObject = 0;        // +0x04: a texture made at run time (the text projector's): none here
    Gear::Vec3 origin;            // +0x08: the matrix's translation
    Gear::Vec3 direction{0, 0, 1};  // +0x14: the projection's direction (normalised by the fill), the Z axis
    f32 width = 1, height = 1;    // +0x20, +0x24: the box's full width and height
    f32 roll = 0;                 // +0x28: about the direction (rad)
    f32 farPlane = 1;             // +0x2C: the box's far end, from the origin along Z
    f32 alpha = 1;                // +0x30
    f32 fadeFraction = 0.5f;      // +0x34: the depth fade's share of the box at each end
    f32 nearPlane = 0;            // +0x38
    f32 lifetime = 0;             // +0x3C: 0 none (any other: create answers -1)
    f32 fadeTime = 2;             // +0x40
    f32 matrix[16] = {};          // +0x44: an explicit matrix (rows X, Y, Z, T), used when its +0x80 isn't 0
    u8 spotAttenuation = 0;       // +0x84: lit by a spot (+0x85 its id); never from the gamecode
    u8 spotId = 0;                // +0x85
};

static_assert(sizeof(TextureProjectorDesc) == 0x88);

class K3D_TextureProjectorManager {
public:
    // vt+0xC (0x5238A0): a projector made from the description (command 0, at the next render's
    // start: 0x523970), its id the next of a counter from 0 (0xD9505C); -1 when the description
    // has a lifetime, though the projector is made.
    virtual i32 create(const TextureProjectorDesc* desc) = 0;

    // vt+0x10 (0x523D60): the projector taken out of its sectors and deleted, at once with `now`,
    // else by command 1 (0x523E20).
    virtual void release(i32 id, i32 now) = 0;

    // vt+0x14 (0x523E80): filled again from the description (command 2, 0x523F20); its sectors stay.
    virtual void update(i32 id, const TextureProjectorDesc* desc) = 0;

    // vt+0x18 (0x404A00): how many projectors there are
    virtual i32 countGet() = 0;

    // vt+0x1C (0x523BD0 -> 0x523C40): the box's full width and height (command 3)
    virtual void sizeSet(i32 id, const f32* size) = 0;

    // vt+0x20 (0x523B10 -> 0x4C2B00): the matrix (command 4); the texture matrix isn't rebuilt
    virtual void matrixSet(i32 id, const Gear::Mat4* matrix) = 0;

    // vt+0x24 (0x523CB0 -> 0x523D10): the far plane (command 5)
    virtual void farSet(i32 id, f32 farPlane) = 0;

    // vt+0x28 (0x523A70 -> 0x523AD0): the alpha (command 6, +0xEC)
    virtual void alphaSet(i32 id, f32 alpha) = 0;

protected:
    ~K3D_TextureProjectorManager() = default;
};
