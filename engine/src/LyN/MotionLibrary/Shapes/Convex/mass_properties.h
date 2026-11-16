#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"
#include "MotionLibrary/Shapes/Convex/Quickhull.h"

// A hull's geometric properties from its vertices and triangles, as 0x8FA840 computes them right
// after the shape is made (docs/formats/motion_library.md 8.1).
namespace LyN::MotionLibrary {

// 0x8F87B0 (+0xF0): the vertices' average (summed in order, times 1/count)
Vec3 vertexAverage(const Vec3* points, u16 count);

// 0x8F8970 (+0x70): the largest distance between two vertices (vt+0x3C / +0x40 / +0x44 read it)
f32 vertexDiameter(const Vec3* points, u16 count);

// 0x8F8C30: the volume (+0x28, vt+0x30), the centre of mass (+0x2C, vt+0x34) and the inertia of
// the volume at unit density about it (+0x40 / +0x50 / +0x60, vt+0x38), by the divergence
// theorem over the triangles (each one's normal turned away from `average`)
struct HullMass {
    f32 volume = 0.0f;
    Vec3 centre;
    Matrix3 inertia;
};

HullMass hullMass(const Vec3* points, const HullTriangle* triangles, u32 triangleCount, Vec3 average);

}  // namespace LyN::MotionLibrary
