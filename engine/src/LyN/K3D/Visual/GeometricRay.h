#pragma once

#include <array>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Visual/Visual.h"
#include "Math/Trmatrix.h"

// K3D_geometric's ray cast (K3D_geometric::b_RayCast, 0x512940): a ray against the triangles of a mesh
// placed by a transform, as the sound fields' area probes cast it (0x6DD790, 0x6DD800 through the
// field's vt+0x6C, 0x7A6370). Transcribed with the exe's operation order (single precision, no fused
// multiply-add: GeometricRay.cpp is built with -ffp-contract=off), so a hit's distance and position
// come out to the last bit; tools/geo_ray_golden.py checks it against the exe's own code
// (docs/formats/physics.md, Geometry ray).
//   RayRecord      the ray record a cast reads and fills (flags, the hit, the triangle tested first)
//   GeometricRay   a mesh's triangles, points, octree and bounding box, and `cast`, the ray against them
// Was: geometric_ray.h / geometric_ray.cpp.
namespace LyN::K3D {

// The ray record a cast reads and fills (0x63D130 clears it; 0x30 bytes of it, then the fields below).
struct RayRecord {
    // The bits of `flags`
    static constexpr u32 kFirstHitEnds = 1;  // bit 0: the first hit ends the cast
    static constexpr u32 kBackFacesHit = 2;  // bit 1: back faces hit too

    // `element`, `triangle`, `cachedElement` and `cachedTriangle` for no triangle
    static constexpr u32 kNone = 0xFFFFFFFF;

    Gear::Vec3 position;       // +0x00 the hit, in world space (0x4AB0C0)
    Gear::Vec3 normal;         // +0x0C the hit triangle's normal through the transform, unit (0x4984F0, 0x498C00)
    f32 distance = 0;          // +0x24 the ray's length; a hit shortens it to the hit's distance
    u32 flags = 0;             // +0x2C bit 0: the first hit ends the cast; bit 1: back faces hit too
    u32 element = kNone;       // +0x30 the hit triangle's element
    u32 triangle = kNone;      // +0x34 and its index in it
    f32 cachedDistance = 0;    // +0x48 (the caller's copy of what the last cast left; nothing reads it)
    u32 cachedElement = kNone;   // +0x4C the triangle tested first (the last cast's hit), −1 for none
    u32 cachedTriangle = kNone;  // +0x50

    // 0x63D130: a record for a ray of the given length (the length of the vector the caller passes), with
    // the cached triangle cleared
    static RayRecord start(u32 flags, Gear::Vec3 vector);
};

// A mesh's triangles, point table, octree and bounding box in the order the exe walks them.
class GeometricRay {
public:
    explicit GeometricRay(const GeometricMesh& mesh);

    // 0x512940: the ray origin + t · direction (both in the world of `matrix`, direction not necessarily unit),
    // t up to ray.distance, against the mesh placed by `matrix`. Returns whether a triangle was hit; the
    // hit (the closest, the first of equal distances in the walk's order, the cached triangle before all)
    // is in `ray`. No element or triangle filter (the callers that pass them, RAY_CastWorld's COB casts,
    // aren't implemented).
    bool cast(const LyN::Math::TrMatrix& matrix, Gear::Vec3 origin, Gear::Vec3 direction, RayRecord& ray) const;

    // 0x511E00: a triangle's tag, the layer's u16 of its two (layer 0 in the low half): 0 when the mesh has none
    u32 triangleTag(u32 element, u32 triangle) const;

    size_t triangleCount() const { return triangleCount_; }

private:
    struct Part {  // an element's triangles
        std::vector<std::array<u16, 3>> triangles;  // the three point indices of each triangle
        std::vector<u32> tags;                      // per triangle, empty without the table
    };

    struct Context;

    bool testTriangle(Context& context) const;
    void walkNode(u32 node, Context& context) const;
    bool walkLeaf(u32 node, Context& context) const;

    std::vector<Gear::Vec3> points_;     // geo+0x30
    std::vector<Part> elements_;         // geo+0x6C
    Octree octree_;                      // geo+0x84, no nodes: none
    Gear::Vec3 boxMin_;                  // the bounding volume's box (geo+0x10, vt+0x2C)
    Gear::Vec3 boxMax_;
    u32 triangleCount_ = 0;              // 0x512040
    bool hasTags_ = false;               // geo+0x8C
};

}  // namespace LyN::K3D
