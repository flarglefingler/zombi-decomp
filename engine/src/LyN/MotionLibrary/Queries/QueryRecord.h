#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// QueryRecord (header): the plain data of a physics query, shared by the shapes' casts and the world's queries:
// the record a query carries (its flags, its filter, its capacity), the four descriptors it can hold (a ray, a sphere
// sweep, a capsule sweep, a box for the CCD pass' contact query) and the hit a shape writes back (ShapeHit).
// Was: query_record.h.
// Specified in docs/formats/motion_library.md 9.1.

namespace LyN::MotionLibrary {

struct Material;

// The bits of QueryRecord::flags (+0x10; the explanation is with the record below)
constexpr u32 kQueryFlagExits = 0x2;               // the hits from inside and the exits
constexpr u32 kQueryFlagAllTriangles = 0x4;        // every triangle of a mesh, for the sweeps
constexpr u32 kQueryFlagBackFaces = 0x80;          // the triangles' back faces, for the rays
constexpr u32 kQueryFlagGroupRules = 0x80000000u;  // the groups' rules in place of the query flags

// The sub-index of a hit on a primitive (a sphere, a capsule, a box): -1, no triangle and no face
constexpr u32 kNoSubIndex = ~0u;

// The ray's descriptor (vtable 0xCB24C0, at the record's +0x58): +0x60 the unit direction, +0x6C
// the length, +0x70 the origin
struct RayDescriptor {
    Vec3 dir;
    f32 length = 0;
    Vec3 origin;
};

// A sphere sweep's (at +0x58): +0x60 the unit direction, +0x6C the length, +0x70 the radius,
// +0x74 the centre at the start, +0x80 / +0x8C the sphere's box there (the centre ∓ the radius)
struct SphereDescriptor {
    Vec3 dir;
    f32 length = 0;
    f32 radius = 0;
    Vec3 centre;
    Vec3 boxMin, boxMax;
};

// A capsule sweep's (at +0x58): +0x60 the unit direction, +0x6C the length, +0x70 the centre at
// the start, +0x7C the axis (unit), +0x88 the half length, +0x8C the radius, +0x90 / +0x9C the
// capsule's box there (the centre ∓ (|axis| × half length + radius))
struct CapsuleDescriptor {
    Vec3 dir;
    f32 length = 0;
    Vec3 centre;
    Vec3 axis;
    f32 halfLength = 0;
    f32 radius = 0;
    Vec3 boxMin, boxMax;
};

// A box's (the CCD pass' contact query, 0x87CD10; the record is 0xF0 bytes with the descriptor at
// +0x60, so its fields are 8 further on than the sphere's and the capsule's): +0x68 the unit
// direction, +0x74 the length, +0x80 / +0x90 / +0xA0 the box's axes (the rows of its frame), +0xB0
// the centre, +0xC0 the half extents, +0xCC / +0xD8 the box's AABB (the centre ∓ Σ|axis_i| · he_i)
struct BoxDescriptor {
    Vec3 dir;
    f32 length = 0;
    Vec3 x, y, z;  // the axes
    Vec3 centre;
    Vec3 halfExtents;
    Vec3 boxMin, boxMax;
};

// A query's record as the library's casts read it (0x80 bytes for a ray, 0x87CC00; 0x98 a sphere
// sweep, 0x87CCA0; 0xA8 a capsule sweep, 0x87CB90; docs/formats/motion_library.md 9.1): its flags,
// its filter, its capacity and its descriptor, which the per-body tests bring into each shape's
// frame before the shape's cast reads it (0x8D41F0, 0x8D47F0, 0x8D3950). A shape's hit (0x24 bytes, the local
// hits' 0x889640) is in the shape's frame; the world's insert (0x8E0A30) takes it into the world.
struct QueryRecord {
    // +0x10: the flags (the params' +0x08: 0 from the gamecode's queries, 0x80 from the sound
    // propagation's ray, 0x5CF8B4). 0x2 the hits from inside and the exits, 0x4 every triangle of
    // a mesh for the sweeps, 0x80 the triangles' back faces for the rays, 0x80000000 the groups'
    // rules in place of the query flags; the casts here transcribe 0 and the rays' 0x80
    u32 flags = 0;
    u64 any = ~0ull;         // +0x18: a shape answers when its query flags share a bit with it
    u64 all = 0;             // +0x20: ... and hold all of these
    u32 materialAny = ~0u;   // +0x28: its material's queriesFlags likewise
    u32 materialAll = 0;     // +0x2C
    u32 maxHits = 0;         // +0x50 & 0x7FFFFFFF (0: an any-hit test)

    // +0x58: the descriptor, by the query's type (one of them)
    RayDescriptor ray;
    SphereDescriptor sphere;
    CapsuleDescriptor capsule;
};

// A shape's hit (0x24 bytes): +0 the point, +0xC the normal, +0x18 the distance along the cast in
// metres, +0x1C the material, +0x20 the sub-index (a mesh's triangle by its original index, a
// hull's face, −1 for a primitive)
struct ShapeHit {
    Vec3 point;
    Vec3 normal;
    f32 distance = 0;
    const Material* material = nullptr;
    u32 subIndex = kNoSubIndex;
};

using ShapeHits = std::vector<ShapeHit>;

}  // namespace LyN::MotionLibrary
