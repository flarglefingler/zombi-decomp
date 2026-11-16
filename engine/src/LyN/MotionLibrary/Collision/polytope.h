#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// A convex polytope as the library's convex routines take it (docs/formats/motion_library.md
// 8.4): the box and the triangle are built on the stack by their routines (0x8B8830), a hull keeps
// its own. +0 its points (12 bytes each, in its frame), +4 its faces (0x14 bytes: the plane's
// normal and offset, n·p = offset on the face, then a u16 point count and the u16 index of its
// first point in +0xC), +8 its edges (8 bytes: its two points' indices, then its two faces'), +0xC
// the faces' points in order, +0x10 / +0x12 / +0x14 the u16 counts of points, faces and edges.
namespace LyN::MotionLibrary {

struct PolytopeFace {
    Vec3 normal;
    f32 offset = 0;
    u16 count = 0, first = 0;
};

struct PolytopeEdge {
    u16 v0 = 0, v1 = 0;  // its points
    u16 f0 = 0, f1 = 0;  // the faces it joins
};

struct Polytope {
    const Vec3* points = nullptr;
    const PolytopeFace* faces = nullptr;
    const PolytopeEdge* edges = nullptr;
    const u16* indices = nullptr;
    u16 pointCount = 0, faceCount = 0, edgeCount = 0;
};

}  // namespace LyN::MotionLibrary
