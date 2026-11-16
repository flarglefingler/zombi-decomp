#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// The .ssg file (tag SSG, resource version 1): a K3D_ShapeSpriteGen, "Shape Sprite Generator",
// the visual engine type 0x56 (ViD_ENGTYPE_ShapeSpriteGen, registered at 0x6CC13F). A set of
// subsystems that spawn GPU sprites on a shape's triangles around the cameras: the rain's surface
// splashes. Format notes: docs/formats/gpu_sprite.md.
namespace LyN::K3D {

struct ShapeSpriteGenFile {
    // A subsystem (0x74 bytes, defaults 0xC150B0, read by 0xC15F50; its fields by their offsets)
    struct Subsystem {
        // +0: 1 a random X flip, 2 a random Y flip (either: a random rotation), 4 a random
        // animation phase, 8 on at the reset (0xC152E0), 0x10 on (runtime); below version 6 the
        // loader adds 8
        u32 flags = 0x18;
        u8 materialIndex = 0;  // +4: the entry of the material list whose first layer it draws
        f32 rate = 1;          // +8: sprites per square metre per second (MDF_Getf 5)
        f32 radius = 10;       // +0x10: the reach around the point ahead of each camera
        f32 innerRadius = 0;   // +0x14 (version 5): none within this of a camera (0: no test)
        f32 ahead = 0;         // +0x18 (version 3): how far ahead of each camera that point is
        f32 fade = 0.1f;       // +0x1C (version 3): the far fade's share of ahead + radius

        // (version 2) m_positionOffsetMin / Max, m_initSpeedMin / Max: world space
        Gear::Vec3 positionOffsetMin, positionOffsetMax, initSpeedMin, initSpeedMax;  // +0x20, +0x2C, +0x38, +0x44
        f32 scaleMin[2] = {1, 1}, scaleMax[2] = {1, 1};  // +0x50, +0x58: m_scaleMin, m_scaleMax
        f32 lifeMin = 1, lifeMax = 1;  // +0x60, +0x64: times the material's lifetime
        u32 color = 0xFFFFFFFF;        // +0x6C: D3DCOLOR (A in the top byte)
        u32 id = 0;                    // +0x70 (version 7): what MDF_Geti 4 answers
    };

    // A triangle of the shape (0x2C bytes, 0xC15A50): its corners, its area and the areas of the
    // part's triangles before it
    struct Triangle {
        Gear::Vec3 a, b, c;
        f32 area = 0;
        f32 start = 0;
    };

    // A part (0x34 bytes, 0xC15830 / 0xC15A50): its triangles, their total area and its box
    struct Part {
        std::vector<Triangle> triangles;
        f32 area = 0;                                   // +0xC
        Gear::Vec3 min{1e7f, 1e7f, 1e7f}, max{-1e7f, -1e7f, -1e7f};  // +0x1C, +0x28
    };

    u32 version = 0;            // the class data's (0xC15DF0); the shipped files are 7
    u32 materialListKey = 0;    // +0x14: the .mat (zd_MAT_LoadCallback)
    std::vector<Subsystem> subsystems;  // +0x30, count +0x34 (one below version 4)

    // The shape (+0x2C, version 1): read when the version isn't 0
    u32 shapeKey = 0;           // the .geo it was made from (flag 0x10000000: never loaded)
    std::vector<Part> parts;
    Gear::Vec3 min, max;        // the shape's box (+0x18, +0x24)
};

// 0xC15DF0 after the modifier header (0x6ECC80) and the visual item's 14-byte block. Throws
// core::LoadError.
ShapeSpriteGenFile parseShapeSpriteGen(const LyN::Resource::Resource& resource);

}  // namespace LyN::K3D
