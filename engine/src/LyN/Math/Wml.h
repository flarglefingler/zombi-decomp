#pragma once

#include "Gear/Math/Math.h"

// The swept-sphere intersection routines the exe links from Wild Magic 2 (Eberly's Wml, template
// code built without optimisation), as they are in ZOMBI.exe: with LyN's changes (the 666 and 667
// codes, the triangle normal passed to the segment test) and the library's own quirks. Used by
// DYN's sphere against triangle (0x7BD850). Addresses and names: docs/formats/physics.md, 2.4.
namespace mth::wml {

struct Triangle {  // Wml::Triangle3<float>: origin, edge0 = V1 − V0, edge1 = V2 − V0
    core::Vec3 origin, edge0, edge1;
};

struct Sphere {    // Wml::Sphere3<float>
    core::Vec3 center;
    f32 radius = 0;
};

struct Segment {   // Wml::Segment3<float>: origin, direction = end − origin
    core::Vec3 origin, direction;
};

// Quantity codes LyN added: the sphere starts overlapping the triangle's face (666, time −1) or one
// of its edges (667, time −1), or (667 with a time ≥ 0) hits an edge of a triangle whose normal
// points up (the Wml normal E1 × E0 has z < −0.9).
constexpr int kEmbedded = 666;
constexpr int kEdge = 667;

// Wml::FindIntersection(Triangle3, Vector3 triVelocity, Sphere3, Vector3 sphVelocity, float& tFirst,
// float tMax, int& quantity, Vector3 points[6]) (0xBBA750).
bool findIntersection(const Triangle& tri, core::Vec3 triVelocity, const Sphere& sphere, core::Vec3 sphVelocity,
                      f32& tFirst, f32 tMax, int& quantity, core::Vec3 points[6]);

// The pieces, exposed for tests.
bool findSphereVertexIntersection(core::Vec3 vertex, const Sphere& sphere, core::Vec3 sphVelocity,
                                  core::Vec3 triVelocity, f32& tFirst, f32 tMax, int& quantity,
                                  core::Vec3 points[6]);  // 0xBBC2B0
bool findIntersection(const Segment& seg, core::Vec3 segVelocity, const Sphere& sphere, core::Vec3 sphVelocity,
                      f32& tFirst, f32 tMax, int& quantity, core::Vec3 points[6], core::Vec3 triNormal);  // 0xBCDFD0
bool findDeepestIntersection(const Segment& seg, const Sphere& sphere, core::Vec3& point);  // 0xBCDB20

// Wml::Vector3<float> operations, in the order the exe computes them.
f32 dot(core::Vec3 a, core::Vec3 b);     // 0xBBCB70: ((0 + a0·b0) + a1·b1) + a2·b2
f32 squaredLength(core::Vec3 a);         // 0xBBCCF0
f32 normalize(core::Vec3& a);            // 0xBBCC40: zero when the length is ≤ Math<float>::EPSILON (1e-7)
core::Vec3 cross(core::Vec3 a, core::Vec3 b);

}  // namespace mth::wml
