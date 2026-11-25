#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Queries/QueryRecord.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// WorldQuery (header): what a query against the world takes and gives, and the calls that ask it.
//   QueryFilter   which bodies, shapes and materials a query may hit (masks and an ignore list)
//   QueryHit,
//   QueryResult   one hit (entity, body, shape entry, position, normal, distance) and the whole answer
//   QueryHits     the hits a query keeps while it runs, nearest first
//   castRay..., castSphere..., castCapsule..., overlapSphere..., overlapBox...   the queries (Rays.cpp, Sweeps.cpp,
//                 WorldQuery.cpp), against the world or a given list of bodies
//   queryFlagsPass, materialPasses, entryPasses, proxyAnswers   the filter's tests on a proxy, a shape entry, a material
// Was: world_query.h (QueryFilter, QueryHit, QueryResult, QueryHits), query_filter.h (the filter's tests).
// Specified in docs/formats/motion_library.md 9, 9.2.

namespace LyN::MotionLibrary {

class Body;
class Entity;
class World;
struct Material;

// A world's queries (docs/formats/motion_library.md 9): the engine queues a cast in a query
// context (0x87E790 -> 0x87D990 ray, 0x87DCB0 sphere, 0x87D810 capsule: the record, 0x87CC00) and
// the context's run (0x8D2760, physics::Interface vt+0xFC) executes it (0x8D60E0): the broadphase
// gathers the candidate bodies (0x8DAA20: the tree's segment walk, each proxy whose query flags
// share a bit with the filter's any-mask), each candidate is tested (0x8D2C50 -> 0x8D41F0 for a
// ray): its entity in the ignore list skips it, a full hit list skips a body no nearer than the
// farthest hit kept and shortens the cast to that hit (0x8DFA30), then each shape entry that
// passes the filter (0x8DF570, 0x889050) gets the cast in its frame (shape vt+0xC, or vt+0x10 for
// an any-hit test, which stops at the first hit) and each of its hits is inserted by distance
// (0x8E0A30: an equal distance goes before the hits kept; once full only a strictly nearer hit
// replaces the farthest). The result is the hits in order (0x8D9030) and whether it hit.
//
// [I] The broadphase's tree isn't built (docs/deviations.md T52): the candidates are the
// broadphase's proxies in the order they joined, those whose box the cast's box meets; the tree's
// walk gives the same candidates in its own order, which shows only in ties, an any-hit test's
// first hit (whose yes or no it doesn't change) and the cast's shortening once full (the ulps of a
// capsule's or a hull's distance, which depend on the length they're cast with).

// A query's filter (the query params' library filter, 0x733D30 at the params' +0x48; without
// params 0xD42790's: any −1, all 0, the materials' −1 and 0)
struct QueryFilter {
    u64 any = ~0ull;
    u64 all = 0;
    u32 materialAny = ~0u;
    u32 materialAll = 0;
    std::vector<const Entity*> ignored;  // the library entities ignored (0x732740: an object's MTNs')
    u32 flags = 0;                       // the params' +0x08 (QueryRecord::flags)
};

// A hit (0x38 bytes, 0x8E0A30): +0 the library entity, +4 / +8 the body, +0xC / +0x10 the shape
// entry's index, +0x14 the sub-index (a mesh's triangle, a hull's face, −1), +0x18 the material,
// +0x1C the position and +0x28 the normal in the world, +0x34 the distance in metres
struct QueryHit {
    Entity* entity = nullptr;
    Body* body = nullptr;
    u32 entry = 0;
    u32 subIndex = ~0u;
    const Material* material = nullptr;
    Vec3 position;
    Vec3 normal;
    f32 distance = 0;
};

struct QueryResult {
    bool hit = false;            // the status' bit 1 (the result's vt+0x10)
    std::vector<QueryHit> hits;  // casts nearest first; overlaps discovery order; at most maxHits
};

// A ray against the world's bodies: from `origin` along the unit `dir` over `length`, at most
// `maxHits` hits (0: an any-hit test, no hit kept)
QueryResult castRayWorld(const World& world, Vec3 origin, Vec3 dir, f32 length, u32 maxHits, const QueryFilter& filter);

// A ray against the bodies of an entity list only (the record kind 2, 0x8D7AD0 -> 0x8D8740 for each body: the
// proxy's query flags and the ray's box, then the body's shapes, 0x8D41F0), the hits in order; the flags' 0x2 lets a
// ray that starts inside a shape hit it and report its exit
QueryResult castRayEntityBodies(const std::vector<Body*>& bodies, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                                const QueryFilter& filter);

// The same against the given candidates, in their order (0x8D2C50's loop of 0x8D41F0)
QueryResult castRayBodies(const std::vector<Body*>& candidates, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                          const QueryFilter& filter);

// The sweeps (MotionLibrary/Queries/Sweeps.cpp): a sphere's or a capsule's descriptor in the world, its
// box at the start (0x87DCB0, 0x87D810), swept along the unit direction over the length against
// the world's bodies or the given candidates (0x8D47F0, 0x8D3950)
SphereDescriptor sphereDescriptor(Vec3 centre, f32 radius, Vec3 dir, f32 length);
CapsuleDescriptor capsuleDescriptor(Vec3 centre, Vec3 axis, f32 halfLength, f32 radius, Vec3 dir, f32 length);
QueryResult castSphereWorld(const World& world, const SphereDescriptor& sphere, u32 maxHits, const QueryFilter& filter);
QueryResult castSphereBodies(const std::vector<Body*>& candidates, const SphereDescriptor& sphere, u32 maxHits,
                             const QueryFilter& filter);
QueryResult castCapsuleWorld(const World& world, const CapsuleDescriptor& capsule, u32 maxHits,
                             const QueryFilter& filter);
QueryResult castCapsuleBodies(const std::vector<Body*>& candidates, const CapsuleDescriptor& capsule, u32 maxHits,
                              const QueryFilter& filter);

// Stationary sphere overlap (0x881160 / 0x880EA0): one record per intersecting
// shape in discovery order, no contact points (query flags 0).
QueryResult overlapSphereWorld(const World& world, Vec3 centre, f32 radius, u32 maxHits, const QueryFilter& filter);

// Stationary box overlap (0x881160 -> 0x880AC0, physics::Interface vt+0xB4; and against a given
// list of bodies, 0x8812B0, vt+0xB0): the box of `halfExtents` in `frame`, the same records as the
// sphere's (the mesh pair's test filters the mesh's triangles by the filter's material masks).
// The library box's frame is the query's: the engine's queries give it the identity rotation.
QueryResult overlapBoxWorld(const World& world, const Transform& frame, Vec3 halfExtents, u32 maxHits,
                            const QueryFilter& filter);
QueryResult overlapBoxBodies(const std::vector<Body*>& candidates, const Transform& frame, Vec3 halfExtents,
                             u32 maxHits, const QueryFilter& filter);

// The hits a query keeps (the context's arrays: the hits' slots and their order by distance)
class QueryHits {
public:
    explicit QueryHits(u32 maxHits) : max_(maxHits) {
        slots_.reserve(maxHits);
        order_.reserve(maxHits);
    }

    u32 count() const { return u32(order_.size()); }
    bool full() const { return max_ != 0 && order_.size() == max_; }
    f32 farthest() const { return slots_[order_.back()].distance; }

    // 0x8E0A30: a shape's hit `hit` of `body`'s entry `entry`, through the shape's world frame `frame`
    void insert(const ShapeHit& hit, Body& body, u32 entry, const Transform& frame);
    std::vector<QueryHit> inOrder() const;

private:
    u32 max_;
    std::vector<QueryHit> slots_;
    std::vector<u16> order_;
};

// A query's filter on the broadphase's proxies and on the bodies' shape entries
// (docs/formats/motion_library.md 9.2).
// 0x8DF570: an entry answers when its query flags share a bit with the any-mask and hold all of
// the all-mask
inline bool queryFlagsPass(const QueryRecord& record, u64 flags) {
    return (record.any & flags) != 0 && (record.all & flags) == record.all;
}

// 0x889050: a material answers when its queriesFlags share a bit with the materials' any-mask and
// hold all of their all-mask
inline bool materialPasses(const QueryRecord& record, const Material* material) {
    const u32 materialFlags = material ? material->queriesFlags : Material::defaultMaterial().queriesFlags;
    return (record.materialAny & materialFlags) != 0 && (materialFlags & record.materialAll) == record.materialAll;
}

// The per-body tests' entry filter (0x8D41F0, 0x8D47F0): its query flags, and its shape's material
// unless the shape is a mesh with per-triangle materials (its triangles filtered in its cast). The
// flags' 0x80000000 (the groups' rules, 0x8E1020) isn't transcribed: the engine leaves them 0
inline bool entryPasses(const QueryRecord& record, const ShapeEntry& entry) {
    const bool perTriangle =
        entry.shape->type() == Shape::kTriMesh && !static_cast<const ShapeMesh&>(*entry.shape).triangleMaterial.empty();
    if (!queryFlagsPass(record, entry.queryFlags)) return false;
    return perTriangle || materialPasses(record, entry.shape->material);
}

// [I] The broadphase's walk (0x913A60 for a cast, 0x9132D0 for a box): a proxy whose shapes' query
// flags (or'ed, +0x28) share a bit with the any-mask (0x91407A) and whose box meets the cast's box
// widened by `margin` (a sweep's shape's half extents; the tree's segment test isn't transcribed:
// docs/deviations.md T52; any proxy the segment meets passes, so only the candidates' count
// differs)
inline bool proxyAnswers(const QueryRecord& record, const Body& body, const Aabb& box, Vec3 margin) {
    if ((body.proxy.queryFlags & record.any) == 0) return false;
    const Aabb& proxyBox = body.proxy.aabb;
    return !(proxyBox.min.x > box.max.x + margin.x || box.min.x - margin.x > proxyBox.max.x ||
             proxyBox.min.y > box.max.y + margin.y || box.min.y - margin.y > proxyBox.max.y ||
             proxyBox.min.z > box.max.z + margin.z || box.min.z - margin.z > proxyBox.max.z);
}

}  // namespace LyN::MotionLibrary
