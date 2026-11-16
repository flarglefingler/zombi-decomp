#pragma once

#include "Pilot/Vec4.h"

// What Pilot locates on its navmeshes and from where: a request's endpoint (0x50 bytes; the labels
// are the navlink side's serializer's, 0x401620: Surface, Backlength, Length, Radius, HintNavIndex,
// Layer, NavlinkType, NavLinkState, PatchType, AreaType, MinHeight, RejectBackface) and the nav index
// a locate fills.
namespace LyN::Pilot {

// A triangle id: (mesh index << 16) | triangle; 0xFFFF in either half is none.
constexpr u32 kNoTriangle = 0xFFFFFFFF;

// 0x401510 constructs one; the path object's conversion (0xBC4D90) and the projection (0xBC45B0)
// fill the fields they set.
struct PathEndpoint {
    Vec4 pos;                              // +0
    Vec4 dir{0, 0, -1, 0};                 // +0x10: the search direction (the request's up, negated)
    u32 surface = 0xFFFFFFFF;              // +0x20: tested against a mesh's kind (+0x11C)
    f32 backlength = 1.0f;                 // +0x24: how far the near search's segment reaches back
    f32 length = 2.0f;                     // +0x28: how far the ray searches along dir
    f32 radius = 0.5f;                     // +0x2C: how far the near search reaches
    u64 navlinkType = 0xFFFFFFFFFFFFFFFF;  // +0x30
    u32 navLinkState = 0xFFFFFFFF;         // +0x38
    u32 hint = kNoTriangle;                // +0x3C HintNavIndex: the previous path's triangle
    f32 minHeight = 0;                     // +0x40
    u8 layer = 0;                          // +0x44
    u8 patchType = 0xFF;                   // +0x45: compared with an area-tested triangle's area type
    u8 areaType = 0xFF;                    // +0x46: a mask the triangles' mask byte must share
    u8 flags = 0x0C;                       // +0x47: bit 0 RejectBackface
};

// A located point (0x40 bytes): the triangle, the point on it, and whether the ray found it inside.
struct NavIndex {
    u32 tri = kNoTriangle;  // +0
    Vec4 posLocal;          // +0x10: in the mesh's frame
    Vec4 pos;               // +0x20: in the world (the same for a static mesh)
    f32 t = 3.40282347e+38f;  // +0x30: how far along the endpoint's ray (FLT_MAX: none)
    bool inside = false;    // +0x34: the ray hit it (the near search's: false)
};

}  // namespace LyN::Pilot
