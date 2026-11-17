#include "MotionLibrary/Queries/Sweeps.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/ContactMeshQueries.h"
#include "MotionLibrary/Queries/query_filter.h"
#include "MotionLibrary/Queries/world_query.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/Queries/ContactQueries.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

// Sweeps (source): the sweeps of a sphere or a capsule against one shape, against the bodies of a world, and the CCD
// pass.
//   - sweepSphereShape, sweepCapsuleShape: the dispatch on the shape's type; a convex shape goes to sweepConvex
//     (Sweeps.h), a triangle mesh to sweepSphereMesh / sweepCapsuleMesh (the triangles keyed by their distance along
//     the sweep, the conservative advancement against each).
//   - castSphereWorld, castCapsuleWorld, castSphereBodies, castCapsuleBodies, sphereDescriptor, capsuleDescriptor: the
//     world's sweeps, as the rays but for the shape's box and frame.
//   - CcdPass::casts, run, removeConstraints: the queries of a fast body's small shapes and the constraints made of
//     their contacts.
// Was: sweep_shapes.cpp, sweep_mesh.cpp, world_sweeps.cpp, CcdPass.cpp.
// Specified in docs/formats/motion_library.md 9.2, 9.3 (the sweeps) and 7 (the CCD pass).

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kNoTriangle = 0xFFFFu;  // the triangle index of no triangle yet, and the sub-index of a hit without one

constexpr f32 kNoHitDistance = std::bit_cast<f32>(0x7F7FFFFFu);  // 0xD25114: FLT_MAX, the nearest hit's start distance

// The shapes as their sweeps' A sides, in their own frames: a sphere its centre (0x8C6B37), a box
// the identity frame and its half extents (0x8BA8E0), a capsule its axis from (0, h, 0) to
// (0, −h, 0) (0x8BAE50), a hull the identity frame and the hull (0x8BB2B0)
template <class SweptSide>
bool sweepConvexShape(Vec3 direction, f32 length, const Shape& shape, const SweptSide& sweptSide, f32 sweptRadius,
                      ShapeHits* hits) {
    switch (shape.type()) {
        case Shape::kSphere: {
            const Gjk::PointSide side{V4{}};
            return sweepConvex(direction, length, side, static_cast<const ShapeSphere&>(shape).radius,
                               shape.hitMaterial(), sweptSide, sweptRadius, hits);
        }
        case Shape::kBox: {
            const Vec3 halfExtents = static_cast<const ShapeBox&>(shape).halfExtents;
            const Gjk::BoxSide side{Frame{}, V4{halfExtents.x, halfExtents.y, halfExtents.z, 0.0f}};
            return sweepConvex(direction, length, side, 0.0f, shape.hitMaterial(), sweptSide, sweptRadius, hits);
        }
        case Shape::kCapsule: {
            const auto& capsule = static_cast<const ShapeCapsule&>(shape);
            const Gjk::SegmentSide side{V4{0.0f, capsule.halfLength, 0.0f, 0.0f},
                                        V4{0.0f, -capsule.halfLength, 0.0f, 0.0f}};

            return sweepConvex(direction, length, side, capsule.radius, shape.hitMaterial(), sweptSide, sweptRadius,
                               hits);
        }
        case Shape::kConvex: {
            const Gjk::HullSide side{Frame{}, &static_cast<const ShapeConvex&>(shape)};
            return sweepConvex(direction, length, side, 0.0f, shape.hitMaterial(), sweptSide, sweptRadius, hits);
        }
        default:
            return false;
    }
}

}  // namespace

bool sweepSphereShape(const QueryRecord& record, const Shape& shape, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C6AF0, by the type less 2 (0x8C6C48's table)
    if (hits) hits->clear();
    if (shape.type() == Shape::kTriMesh)
        return sweepSphereMesh(record, static_cast<const ShapeMesh&>(shape), centre, radius, hits);
    const Gjk::PointSide sweptSide{centre};

    return sweepConvexShape(record.sphere.dir, record.sphere.length, shape, sweptSide, radius, hits);
}

bool sweepCapsuleShape(const QueryRecord& record, const Shape& shape, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C6D50, by the type less 2 (0x8C6EA8's table)
    if (hits) hits->clear();
    if (shape.type() == Shape::kTriMesh)
        return sweepCapsuleMesh(record, static_cast<const ShapeMesh&>(shape), p0, p1, radius, hits);
    const Gjk::SegmentSide sweptSide{p0, p1};

    return sweepConvexShape(record.capsule.dir, record.capsule.length, shape, sweptSide, radius, hits);
}

// The sweeps against a triangle mesh (0x8C5230 a sphere, 0x8C5D10 a capsule; docs/formats/
// motion_library.md 9.3), in the mesh's frame: the triangles the swept shape's box may meet (the
// tree's walk, 0x886F60), each keyed by how far the shape must travel along the direction before
// its leading point reaches the triangle's nearest vertex (the vertices' least projection less the
// leading point's projection and the radius), sorted by that key (a binary search, an equal key
// before), then scanned in that order until a key passes the nearest hit's distance: a triangle
// facing the sweep (its normal (P1 − P0) × (P2 − P0) at most 0 along the direction) that passes
// its own material's filter gets the conservative advancement against it (the triangle's
// routines, 32 iterations), and the nearest time is kept (a strictly nearer one replaces it). The
// one hit, when any advancement hit, at the nearest triangle's point with its normal, its
// sub-index the triangle's original index. The shape's scale (+0x2C) scales the points.
namespace {

struct Keyed {
    u16 triangle;
    f32 key;
};

// The common body of 0x8C5230 and 0x8C5D10: `B` the swept side (a point or a segment), `lead`
// its leading point, `c` / `e` the centre and half extents of the shape's box at the start
// (in the code: `sweptSide`, `leadingPoint`, `boxCentre` and `boxHalfExtents`). It stays one
// function: it mirrors the two routines' shared body, and a cut changes the inlining of the helpers.
template <class SweptSide>
bool sweepMesh(const ShapeMesh& mesh, Vec3 direction, f32 length, Vec3 boxCentre, Vec3 boxHalfExtents,
               const SweptSide& sweptSide, V4 leadingPoint, f32 radius, const QueryRecord& record, ShapeHits* hits) {
    const MeshData& data = *mesh.data;
    const Vec3 scale = mesh.scale;  // (1, 1, 1) without the shape
    const f32 dirX = direction.x;
    const f32 dirY = direction.y;
    const f32 dirZ = direction.z;

    // the leading point's projection and the radius ((x·dx + y·dy) + z·dz) + r
    const f32 base = ((leadingPoint.x * dirX + leadingPoint.y * dirY) + leadingPoint.z * dirZ) + radius;
    auto project = [&](Vec3 point) {
        return ((scale.x * point.x) * dirX + (point.y * scale.y) * dirY) + (point.z * scale.z) * dirZ;
    };

    std::vector<Keyed> keyed;

    sweptCandidates(mesh, boxCentre, direction, length, boxHalfExtents, [&](u32 triangleIndex) {
        const auto& corners = data.triangles()[triangleIndex];
        f32 least = project(data.points()[corners[0]]);
        const f32 projection1 = project(data.points()[corners[1]]);
        const f32 projection2 = project(data.points()[corners[2]]);

        if (!(projection1 - least >= 0.0f)) least = projection1;
        if (!(projection2 - least >= 0.0f)) least = projection2;
        const f32 key = least - base;

        // the binary search (0x8C5673): past a greater key, before a smaller one; an equal (or
        // unordered) key goes where the search meets it
        i32 high = i32(keyed.size());
        i32 low = -1;
        u32 insertAt = u32(high);

        if (high != 0) {
            for (;;) {
                const i32 middle = (high + low) >> 1;
                const f32 middleKey = keyed[size_t(middle)].key;
                if (middleKey > key) {
                    high = middle;
                } else if (key > middleKey) {
                    low = middle;
                } else {
                    high = middle;
                    break;
                }

                if (high == low + 1) break;
            }

            insertAt = u32(high);
        }

        keyed.insert(keyed.begin() + insertAt, Keyed{u16(triangleIndex), key});
    });

    const V4 velocity{length * dirX, length * dirY, dirZ * length, 0.0f};
    const bool perTriangle = !mesh.triangleMaterial.empty();
    const Material* material = mesh.hitMaterial();
    f32 bestDistance = kNoHitDistance;  // the nearest hit's distance
    f32 bestTime = 1.0f;
    u32 bestTriangle = kNoTriangle;
    Vec3 bestPoint;
    Vec3 bestNormal;
    bool anyHit = false;

    for (const Keyed& entry : keyed) {
        if (entry.key > bestDistance) break;
        const u32 triangleIndex = entry.triangle;
        if (perTriangle) {
            // 0x8C581E: the triangle's own material against the record's materials' masks
            const Material* ownMaterial = mesh.materialOf(triangleIndex);
            if (!ownMaterial) ownMaterial = &Material::defaultMaterial();
            if ((record.materialAny & ownMaterial->queriesFlags) == 0 ||
                (record.materialAll & ownMaterial->queriesFlags) != record.materialAll)
                continue;
        }

        const auto& corners = data.triangles()[triangleIndex];
        const Vec3 pointA = data.points()[corners[0]];
        const Vec3 pointB = data.points()[corners[1]];
        const Vec3 pointC = data.points()[corners[2]];
        const V4 vertex0{pointA.x * scale.x, pointA.y * scale.y, pointA.z * scale.z, 0.0f};
        const V4 vertex1{scale.x * pointB.x, pointB.y * scale.y, pointB.z * scale.z, 0.0f};
        const V4 vertex2{pointC.x * scale.x, pointC.y * scale.y, pointC.z * scale.z, 0.0f};

        // facing the sweep: ((n.x·dx + n.y·dy) + n.z·dz) at most 0 (a NaN passes), n = e1 × e2
        const f32 edge1X = vertex1.x - vertex0.x;
        const f32 edge1Y = vertex1.y - vertex0.y;
        const f32 edge1Z = vertex1.z - vertex0.z;
        const f32 edge2X = vertex2.x - vertex0.x;
        const f32 edge2Y = vertex2.y - vertex0.y;
        const f32 edge2Z = vertex2.z - vertex0.z;
        const f32 normalX = edge1Y * edge2Z - edge1Z * edge2Y;
        const f32 normalY = edge1Z * edge2X - edge1X * edge2Z;
        const f32 normalZ = edge1X * edge2Y - edge1Y * edge2X;

        if ((normalX * dirX + normalY * dirY) + normalZ * dirZ > 0.0f) continue;
        const Gjk::TriangleSide triangleSide{{vertex0, vertex1, vertex2}};
        AdvanceOut advance;
        if (!conservativeAdvance(triangleSide, 0.0f, V4{}, sweptSide, radius, velocity, true, kSweepMaxIterations,
                                 advance))
            continue;
        anyHit = true;
        if (!(bestTime > advance.t)) continue;
        bestPoint = advance.onA;
        bestNormal = advance.normal;
        bestDistance = length * advance.t;
        bestTriangle = triangleIndex;
        bestTime = advance.t;
        if (perTriangle)
            material = mesh.materialOf(triangleIndex) ? mesh.materialOf(triangleIndex) : &Material::defaultMaterial();
    }

    if (anyHit && hits) {
        ShapeHit hit;
        hit.point = bestPoint;
        hit.normal = bestNormal;
        hit.distance = length * bestTime;
        hit.material = material;
        hit.subIndex = bestTriangle == kNoTriangle ? kNoTriangle : data.originalIndex(bestTriangle);
        hits->push_back(hit);
    }

    return anyHit;
}

}  // namespace

bool sweepSphereMesh(const QueryRecord& record, const ShapeMesh& mesh, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C5230: the sphere's box' half extents max − (max + min) × 0.5
    const SphereDescriptor& descriptor = record.sphere;
    const Vec3 halfExtents{descriptor.boxMax.x - (descriptor.boxMax.x + descriptor.boxMin.x) * 0.5f,
                           descriptor.boxMax.y - (descriptor.boxMax.y + descriptor.boxMin.y) * 0.5f,
                           descriptor.boxMax.z - (descriptor.boxMax.z + descriptor.boxMin.z) * 0.5f};
    const Gjk::PointSide sweptSide{centre};

    return sweepMesh(mesh, descriptor.dir, descriptor.length, descriptor.centre, halfExtents, sweptSide, centre, radius,
                     record, hits);
}

bool sweepCapsuleMesh(const QueryRecord& record, const ShapeMesh& mesh, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C5D10: the leading end the one further along the direction ((p1 − p0) · d, the packed
    // products summed (y + x) + z: p1 when above 0, else p0)
    const CapsuleDescriptor& descriptor = record.capsule;
    const Vec3 halfExtents{descriptor.boxMax.x - (descriptor.boxMax.x + descriptor.boxMin.x) * 0.5f,
                           descriptor.boxMax.y - (descriptor.boxMax.y + descriptor.boxMin.y) * 0.5f,
                           descriptor.boxMax.z - (descriptor.boxMax.z + descriptor.boxMin.z) * 0.5f};
    const V4 directionLanes{descriptor.dir.x, descriptor.dir.y, descriptor.dir.z, 0.0f};
    const V4 products = (p1 - p0) * directionLanes;
    const V4 sum = (products.yyyy() + products.xxxx()) + products.zzzz();
    const V4 leadingPoint = 0.0f < sum.x ? p1 : p0;
    const Gjk::SegmentSide sweptSide{p0, p1};

    return sweepMesh(mesh, descriptor.dir, descriptor.length, descriptor.centre, halfExtents, sweptSide, leadingPoint,
                     radius, record, hits);
}

// The world's sweeps (docs/formats/motion_library.md 9.2, 9.3): a sphere (0x87DCB0 -> 0x87D5E0,
// run by 0x8D6250 -> 0x8D7CA0 -> 0x8D47F0) or a capsule (0x87D810 -> 0x87D3E0, run by 0x8D5DC0 ->
// 0x8D76D0 -> 0x8D3950) against the candidate bodies, as the ray (MotionLibrary/Queries/world_query.cpp)
// but for the kind tested first, the early-out against the body's box widened by the swept
// shape's (0x8DFB90, 0x8DF870), the descriptor's save and restore (0x8CF210, 0x8CF130 /
// 0x87D270) and the shape's frame (0x8E1C50, 0x8E19F0: the centre, the axis and the direction
// through the inverse rotation, the box about the new centre).
namespace {

// 0x8DFB90 / 0x8DF870: a full list and a body whose box, widened by the swept shape's half
// extents, is no nearer the shape's centre than the farthest hit kept; the cast shortened to that
// hit
bool sweepBeyondFarthest(const QueryRecord& record, Vec3 centre, Vec3 boxMin, Vec3 boxMax, f32& length,
                         const Body& body, const QueryHits& hits, bool hit) {
    if (!hit || record.maxHits == 0 || hits.count() != record.maxHits) return false;
    const f32 halfX = (boxMax.x - boxMin.x) * 0.5f;
    const f32 halfY = (boxMax.y - boxMin.y) * 0.5f;
    const f32 halfZ = (boxMax.z - boxMin.z) * 0.5f;
    const Aabb& box = body.proxy.aabb;
    const f32 maxX = box.max.x + halfX;
    const f32 minX = box.min.x - halfX;
    const f32 minY = box.min.y - halfY;
    const f32 minZ = box.min.z - halfZ;
    const f32 maxY = box.max.y + halfY;
    const f32 maxZ = box.max.z + halfZ;
    const f32 boxCentreX = (maxX + minX) * 0.5f;
    const f32 boxCentreY = (maxY + minY) * 0.5f;
    const f32 boxCentreZ = (maxZ + minZ) * 0.5f;
    f32 gapX = std::fabs(centre.x - boxCentreX) - (boxCentreX - minX);
    f32 gapZ = std::fabs(centre.z - boxCentreZ) - (boxCentreZ - minZ);
    f32 gapY = std::fabs(centre.y - boxCentreY) - (boxCentreY - minY);

    if (-gapX >= 0.0f) gapX = 0.0f;
    if (-gapY >= 0.0f) gapY = 0.0f;
    if (-gapZ >= 0.0f) gapZ = 0.0f;
    const f32 farthest = hits.farthest();
    length = farthest;

    return (gapY * gapY + gapX * gapX) + gapZ * gapZ >= farthest * farthest;
}

bool ignoredBy(const QueryFilter& filter, const Body& body) {
    for (const Entity* ignoredEntity : filter.ignored)
        if (body.entity() == ignoredEntity) return true;
    return false;
}

// The entries' loop the three per-body tests share (0x8D41F0's, 0x8D47F0's, 0x8D3950's): before
// each entry but the first, once full, the cast cut to the farthest hit; each entry the filter
// passes gets `frameTo` (the descriptor into the shape's frame) and `sweep` (the shape's cast,
// with or without a list)
template <class FrameTo, class Sweep>
void sweepEntries(QueryRecord& record, f32& length, Body& body, QueryHits& hits, bool& hit, bool& keepGoing,
                  FrameTo&& frameTo, Sweep&& sweep) {
    bool anyHit = false;
    const std::vector<ShapeEntry>& entries = body.entries();

    for (u32 i = 0; i < entries.size(); i++) {
        if (!keepGoing) break;
        if (i != 0 && hits.count() != 0 && hits.count() == record.maxHits) length = hits.farthest();
        const ShapeEntry& entry = entries[i];
        if (!entry.shape) continue;
        if (!entryPasses(record, entry)) continue;
        const Transform frame = entry.transformIn(body.transform());
        frameTo(frame);
        if (record.maxHits == 0) {
            anyHit = sweep(*entry.shape, nullptr) || anyHit;
            keepGoing = !anyHit;
        } else {
            ShapeHits shapeHits;
            const bool shapeHit = sweep(*entry.shape, &shapeHits);
            if (shapeHit)
                for (const ShapeHit& found : shapeHits) hits.insert(found, body, i, frame);
            anyHit = anyHit || shapeHit;
            keepGoing = true;
        }
    }

    if (anyHit) hit = true;
}

// 0x8D47F0
void testSphereBody(QueryRecord& record, Body& body, const QueryFilter& filter, QueryHits& hits, bool& hit,
                    bool& keepGoing) {
    if (body.proxy.kind != Body::kStatic && body.proxy.kind != Body::kRigid) return;
    if (!filter.ignored.empty() && ignoredBy(filter, body)) return;
    SphereDescriptor& descriptor = record.sphere;
    if (sweepBeyondFarthest(record, descriptor.centre, descriptor.boxMin, descriptor.boxMax, descriptor.length, body,
                            hits, hit))
        return;
    const SphereDescriptor saved = descriptor;  // 0x8CF210

    sweepEntries(
        record, descriptor.length, body, hits, hit, keepGoing,
        [&](const Transform& frame) {
            // 0x8E1C50
            descriptor.centre = frame.rotateInverse(saved.centre - frame.t);
            descriptor.dir = frame.rotateInverse(saved.dir);
            descriptor.boxMin = {descriptor.centre.x - descriptor.radius, descriptor.centre.y - descriptor.radius,
                                 descriptor.centre.z - descriptor.radius};
            descriptor.boxMax = {descriptor.radius + descriptor.centre.x, descriptor.centre.y + descriptor.radius,
                                 descriptor.centre.z + descriptor.radius};
        },
        [&](const Shape& shape, ShapeHits* shapeHits) {
            // 0x8DE7A0 / 0x8DF060: the centre with its w lane cleared
            return sweepSphereShape(record, shape,
                                    V4{descriptor.centre.x, descriptor.centre.y, descriptor.centre.z, 0.0f},
                                    descriptor.radius, shapeHits);
        });
    descriptor = saved;  // (+0x5C .. +0x94: the cuts inside the body undone)
}

// 0x8D3950
void testCapsuleBody(QueryRecord& record, Body& body, const QueryFilter& filter, QueryHits& hits, bool& hit,
                     bool& keepGoing) {
    if (body.proxy.kind != Body::kStatic && body.proxy.kind != Body::kRigid) return;
    if (!filter.ignored.empty() && ignoredBy(filter, body)) return;
    CapsuleDescriptor& descriptor = record.capsule;
    if (sweepBeyondFarthest(record, descriptor.centre, descriptor.boxMin, descriptor.boxMax, descriptor.length, body,
                            hits, hit))
        return;
    const CapsuleDescriptor saved = descriptor;  // 0x8CF130
    sweepEntries(
        record, descriptor.length, body, hits, hit, keepGoing,
        [&](const Transform& frame) {
            // 0x8E19F0
            descriptor.centre = frame.rotateInverse(saved.centre - frame.t);
            descriptor.axis = frame.rotateInverse(saved.axis);
            descriptor.dir = frame.rotateInverse(saved.dir);
            const f32 halfLength = descriptor.halfLength;
            const f32 extentX = std::fabs(halfLength * descriptor.axis.x) + descriptor.radius;
            const f32 extentY = std::fabs(descriptor.axis.y * halfLength) + descriptor.radius;
            const f32 extentZ = std::fabs(descriptor.axis.z * halfLength) + descriptor.radius;

            descriptor.boxMin = {descriptor.centre.x - extentX, descriptor.centre.y - extentY,
                                 descriptor.centre.z - extentZ};
            descriptor.boxMax = {extentX + descriptor.centre.x, extentY + descriptor.centre.y,
                                 extentZ + descriptor.centre.z};
        },
        [&](const Shape& shape, ShapeHits* shapeHits) {
            // 0x8DE290 / 0x8DEF80: the axis' ends centre ∓ axis × h, their w lanes cleared
            const f32 halfLength = descriptor.halfLength;
            const f32 offsetX = descriptor.axis.x * halfLength;
            const f32 offsetY = descriptor.axis.y * halfLength;
            const f32 offsetZ = descriptor.axis.z * halfLength;
            const V4 end0{descriptor.centre.x - offsetX, descriptor.centre.y - offsetY, descriptor.centre.z - offsetZ,
                          0.0f};
            const V4 end1{descriptor.centre.x + offsetX, descriptor.centre.y + offsetY, descriptor.centre.z + offsetZ,
                          0.0f};

            return sweepCapsuleShape(record, shape, end0, end1, descriptor.radius, shapeHits);
        });
    descriptor = saved;  // 0x87D270 (+0x5C .. +0xA4)
}

QueryRecord sweepRecord(u32 maxHits, const QueryFilter& filter) {
    QueryRecord record;
    record.flags = filter.flags;
    record.any = filter.any;
    record.all = filter.all;
    record.materialAny = filter.materialAny;
    record.materialAll = filter.materialAll;
    record.maxHits = maxHits;

    return record;
}

template <class Test>
QueryResult runBodies(QueryRecord& record, const std::vector<Body*>& candidates, const QueryFilter& filter,
                      Test&& test) {
    QueryHits hits(record.maxHits);
    bool hit = false;
    bool keepGoing = true;

    for (Body* candidate : candidates) {
        if (!keepGoing) break;
        test(record, *candidate, filter, hits, hit, keepGoing);
    }

    QueryResult result;
    result.hit = hit;
    result.hits = hits.inOrder();
    return result;
}

// The broadphase's candidates for a swept box (the segment from `centre` along `direction` × `length`, its
// half extents `halfExtents`)
std::vector<Body*> sweepCandidates(const World& world, const QueryRecord& record, Vec3 centre, Vec3 direction,
                                   f32 length, Vec3 halfExtents) {
    const Vec3 end{centre.x + direction.x * length, centre.y + direction.y * length, centre.z + direction.z * length};
    const Aabb box{{std::min(centre.x, end.x), std::min(centre.y, end.y), std::min(centre.z, end.z)},
                   {std::max(centre.x, end.x), std::max(centre.y, end.y), std::max(centre.z, end.z)}};
    std::vector<Body*> bodies;

    for (Body* body : world.broadPhase().proxies())
        if (proxyAnswers(record, *body, box, halfExtents)) bodies.push_back(body);
    return bodies;
}

}  // namespace

SphereDescriptor sphereDescriptor(Vec3 centre, f32 radius, Vec3 dir, f32 length) {
    // 0x87DCB0: the box the centre ∓ the radius
    SphereDescriptor descriptor;
    descriptor.dir = dir;
    descriptor.length = length;
    descriptor.radius = radius;
    descriptor.centre = centre;
    descriptor.boxMin = {centre.x - radius, centre.y - radius, centre.z - radius};
    descriptor.boxMax = {centre.x + radius, centre.y + radius, centre.z + radius};

    return descriptor;
}

CapsuleDescriptor capsuleDescriptor(Vec3 centre, Vec3 axis, f32 halfLength, f32 radius, Vec3 dir, f32 length) {
    // 0x87D810: the box the centre ∓ (|axis × h| + r) per axis
    CapsuleDescriptor descriptor;
    descriptor.dir = dir;
    descriptor.length = length;
    descriptor.centre = centre;
    descriptor.axis = axis;
    descriptor.halfLength = halfLength;
    descriptor.radius = radius;
    const f32 extentZ = std::fabs(axis.z * halfLength) + radius;
    const f32 extentX = std::fabs(axis.x * halfLength) + radius;
    const f32 extentY = std::fabs(axis.y * halfLength) + radius;

    descriptor.boxMin = {centre.x - extentX, centre.y - extentY, centre.z - extentZ};
    descriptor.boxMax = {centre.x + extentX, centre.y + extentY, centre.z + extentZ};
    return descriptor;
}

QueryResult castSphereBodies(const std::vector<Body*>& candidates, const SphereDescriptor& sphere, u32 maxHits,
                             const QueryFilter& filter) {
    // 0x8D7CA0's loop of 0x8D47F0
    QueryRecord record = sweepRecord(maxHits, filter);
    record.sphere = sphere;
    return runBodies(record, candidates, filter, testSphereBody);
}

QueryResult castCapsuleBodies(const std::vector<Body*>& candidates, const CapsuleDescriptor& capsule, u32 maxHits,
                              const QueryFilter& filter) {
    // 0x8D76D0's loop of 0x8D3950
    QueryRecord record = sweepRecord(maxHits, filter);
    record.capsule = capsule;
    return runBodies(record, candidates, filter, testCapsuleBody);
}

QueryResult castSphereWorld(const World& world, const SphereDescriptor& sphere, u32 maxHits,
                            const QueryFilter& filter) {
    // 0x8D6250: the broadphase's walk with the sphere's box (+0x80)
    const QueryRecord record = sweepRecord(maxHits, filter);
    const Vec3 halfExtents{(sphere.boxMax.x - sphere.boxMin.x) * 0.5f, (sphere.boxMax.y - sphere.boxMin.y) * 0.5f,
                           (sphere.boxMax.z - sphere.boxMin.z) * 0.5f};

    return castSphereBodies(sweepCandidates(world, record, sphere.centre, sphere.dir, sphere.length, halfExtents),
                            sphere, maxHits, filter);
}

QueryResult castCapsuleWorld(const World& world, const CapsuleDescriptor& capsule, u32 maxHits,
                             const QueryFilter& filter) {
    // 0x8D5DC0: the broadphase's walk with the capsule's box (+0x90)
    const QueryRecord record = sweepRecord(maxHits, filter);
    const Vec3 halfExtents{(capsule.boxMax.x - capsule.boxMin.x) * 0.5f, (capsule.boxMax.y - capsule.boxMin.y) * 0.5f,
                           (capsule.boxMax.z - capsule.boxMin.z) * 0.5f};

    return castCapsuleBodies(sweepCandidates(world, record, capsule.centre, capsule.dir, capsule.length, halfExtents),
                             capsule, maxHits, filter);
}

namespace {

constexpr f32 kSlowest = 1e-4f;  // 0xD25064 (0x38D1B717): the speed² under which a body isn't cast
constexpr f32 kMargin = 1.1111112f;  // 0xCB3428 (0x3F8E38E4): the motion's allowance for a small shape

}  // namespace

// 0x90E760 for one body of the set. It stays one function: it mirrors the routine's per-shape loop with the
// sphere, capsule and box arms, and the old objects differ only by two inlined callees (accepted at the merge).
std::vector<ContactQuery> CcdPass::casts(const RigidBody& body, f32 stepTime) {
    // 0x90E760 for one body of the set: the velocity (+0x140) of this step
    std::vector<ContactQuery> queries;
    const Vec3 velocity = body.linearVelocity;
    const f32 speedSquared = (velocity.x * velocity.x + velocity.y * velocity.y) + velocity.z * velocity.z;

    if (kSlowest > speedSquared) return queries;
    const f32 speed = std::sqrt(speedSquared);
    const f32 inverseSpeed = 1.0f / speed;
    const Vec3 direction{velocity.x * inverseSpeed, velocity.y * inverseSpeed, velocity.z * inverseSpeed};
    const f32 length = stepTime * speed;  // the motion of this step
    const f32 margin = length * kMargin;
    const Transform& bodyTransform = body.transform();

    for (const ShapeEntry& entry : body.entries()) {
        if (!entry.shape || !(entry.flags & ShapeEntry::Flag10)) continue;
        const Transform local = entry.local ? *entry.local : Transform{};
        ContactQuery query;
        query.masks = FilterMasks{entry.group, entry.rules, entry.localGroup, entry.localRules};
        query.entity = body.entity();
        query.material = entry.shape->hitMaterial();  // the record's +0x30 / +0x38: the shape's material masks
        if (entry.shape->type() == Shape::kSphere) {
            // a sphere whose radius is under the margin: its centre in the world
            const f32 radius = static_cast<const ShapeSphere&>(*entry.shape).radius;
            if (!(radius <= margin && margin != radius)) continue;
            query.kind = ContactQuery::Kind::Sphere;
            query.sphere = sphereDescriptor(bodyTransform.apply(local.t), radius, direction, length);
        } else if (entry.shape->type() == Shape::kCapsule) {
            // a capsule whose reach along the motion, |axis·dir|·h + r, is under it
            const auto& capsule = static_cast<const ShapeCapsule&>(*entry.shape);
            const Vec3 axis = bodyTransform.rotate(local.y);
            const f32 along = dotYXZ(axis, direction);

            if (!(std::fabs(along * capsule.halfLength) + capsule.radius < margin)) continue;
            query.kind = ContactQuery::Kind::Capsule;
            query.capsule = capsuleDescriptor(bodyTransform.apply(local.t), axis, capsule.halfLength, capsule.radius,
                                              direction, length);
        } else if (entry.shape->type() == Shape::kBox) {
            // 0x90EB82: the entry's frame in the world (the local rotation through the body's,
            // 0x8E8540), the reach Σ|he·(axis·dir)| (each axis·dir summed (y + x) + z, the terms
            // (he.y·|a1| + he.x·|a0|) + he.z·|a2|) under the margin; then the descriptor 0x87CD10
            const Vec3 halfExtents = static_cast<const ShapeBox&>(*entry.shape).halfExtents;

            // (an entry without a local transform goes through 0x8E8540 with the identity all the
            // same: unlike the narrowphase's frames, no shortcut: a -0 of the body's rows becomes +0)
            const Transform frame{bodyTransform.rotate(local.x), bodyTransform.rotate(local.y),
                                  bodyTransform.rotate(local.z), bodyTransform.apply(local.t)};
            const f32 reach0 = std::fabs(dotYXZ(frame.x, direction));
            const f32 reach1 = std::fabs(dotYXZ(frame.y, direction));
            const f32 reach2 = std::fabs(dotYXZ(frame.z, direction));

            if (!((halfExtents.y * reach1 + halfExtents.x * reach0) + halfExtents.z * reach2 < margin)) continue;
            query.kind = ContactQuery::Kind::Box;
            query.box = boxDescriptor(frame, halfExtents, direction, length);
        } else {
            continue;
        }

        queries.push_back(query);
    }

    return queries;
}

void CcdPass::run() {
    // 0x90E760: the set walked in order (S+0x7C)
    for (Body* body : world_.ccdBodies()) {
        if (!body->proxy.movable()) continue;
        auto& rigidBody = static_cast<RigidBody&>(*body);
        for (const ContactQuery& query : casts(rigidBody, stepTime_)) {
            // 0x90E4F0: each contact with another body makes a constraint, in the entity's list
            // when both bodies are of one entity, else in the world's
            const std::vector<ContactHit> hits = runContactQuery(world_, query);
            const bool trace = Gear::traceOn(Gear::Channel::Ccd);  // debug: each constraint made
            if (trace && hits.size() >= query.maxHits / 2)
                Gear::trace(Gear::Channel::Ccd, "ccd %s: a query of %zu hits (the limit is %u)\n",
                            body->entity()->name().c_str(), hits.size(), query.maxHits);
            for (const ContactHit& contact : hits) {
                if (contact.body == body) continue;
                auto constraint =
                    std::make_unique<CcdConstraint>(*body, *contact.body, contact.point, contact.normal, contact.depth);
                Constraint* added;

                if (body->entity() == contact.body->entity())
                    added = &body->entity()->addConstraint(std::move(constraint));
                else
                    added = &world_.addConstraint(std::move(constraint));
                made_.push_back(added);
                if (trace) {
                    const Vec3 velocity = rigidBody.linearVelocity;
                    Gear::trace(
                        Gear::Channel::Ccd, "ccd %s x %s: depth %.4f n (%.3f %.3f %.3f) v %.2f at (%.3f %.3f %.3f)\n",
                        body->entity()->name().c_str(), contact.body->entity()->name().c_str(), contact.depth,
                        contact.normal.x, contact.normal.y, contact.normal.z,
                        std::sqrt((velocity.x * velocity.x + velocity.y * velocity.y) + velocity.z * velocity.z),
                        rigidBody.transform().t.x, rigidBody.transform().t.y, rigidBody.transform().t.z);
                }
            }
        }
    }
}

void CcdPass::removeConstraints() {
    // 0x90E700: out of the entity's list or the world's, then freed
    for (Constraint* constraint : made_) {
        if (constraint->bodyA->entity() == constraint->bodyB->entity())
            constraint->bodyA->entity()->removeConstraint(*constraint);
        else
            world_.removeConstraint(*constraint);
    }

    made_.clear();
}

}  // namespace LyN::MotionLibrary
