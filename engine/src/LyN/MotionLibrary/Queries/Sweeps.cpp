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

// Sweeps (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sweep_shapes.cpp                  (no class of its own)
//   sweep_mesh.cpp                    (no class of its own)
//   world_sweeps.cpp                  (no class of its own)
//   CcdPass.cpp                       (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// The shapes as their sweeps' A sides, in their own frames: a sphere its centre (0x8C6B37), a box
// the identity frame and its half extents (0x8BA8E0), a capsule its axis from (0, h, 0) to
// (0, −h, 0) (0x8BAE50), a hull the identity frame and the hull (0x8BB2B0)
template <class B>
bool sweepConvexShape(Vec3 dir, f32 length, const Shape& s, const B& b, f32 rB, ShapeHits* hits) {
    switch (s.type()) {
        case Shape::kSphere: {
            const Gjk::PointSide a{V4{}};
            return sweepConvex(dir, length, a, static_cast<const ShapeSphere&>(s).radius, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kBox: {
            const Vec3 he = static_cast<const ShapeBox&>(s).halfExtents;
            const Gjk::BoxSide a{Frame{}, V4{he.x, he.y, he.z, 0.0f}};
            return sweepConvex(dir, length, a, 0.0f, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kCapsule: {
            const auto& c = static_cast<const ShapeCapsule&>(s);
            const Gjk::SegmentSide a{V4{0.0f, c.halfLength, 0.0f, 0.0f}, V4{0.0f, -c.halfLength, 0.0f, 0.0f}};
            return sweepConvex(dir, length, a, c.radius, s.hitMaterial(), b, rB, hits);
        }
        case Shape::kConvex: {
            const Gjk::HullSide a{Frame{}, &static_cast<const ShapeConvex&>(s)};
            return sweepConvex(dir, length, a, 0.0f, s.hitMaterial(), b, rB, hits);
        }
        default:
            return false;
    }
}

}  // namespace

bool sweepSphereShape(const QueryRecord& q, const Shape& s, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C6AF0, by the type less 2 (0x8C6C48's table)
    if (hits) hits->clear();
    if (s.type() == Shape::kTriMesh) return sweepSphereMesh(q, static_cast<const ShapeMesh&>(s), centre, radius, hits);
    const Gjk::PointSide b{centre};

    return sweepConvexShape(q.sphere.dir, q.sphere.length, s, b, radius, hits);
}

bool sweepCapsuleShape(const QueryRecord& q, const Shape& s, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C6D50, by the type less 2 (0x8C6EA8's table)
    if (hits) hits->clear();
    if (s.type() == Shape::kTriMesh) return sweepCapsuleMesh(q, static_cast<const ShapeMesh&>(s), p0, p1, radius, hits);
    const Gjk::SegmentSide b{p0, p1};

    return sweepConvexShape(q.capsule.dir, q.capsule.length, s, b, radius, hits);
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
template <class B>
bool sweepMesh(const ShapeMesh& m, Vec3 dir, f32 length, Vec3 c, Vec3 e, const B& b, V4 lead, f32 radius,
               const QueryRecord& q, ShapeHits* hits) {
    const MeshData& data = *m.data;
    const Vec3 s = m.scale;  // (1, 1, 1) without the shape
    const f32 dx = dir.x, dy = dir.y, dz = dir.z;

    // the leading point's projection and the radius ((x·dx + y·dy) + z·dz) + r
    const f32 base = ((lead.x * dx + lead.y * dy) + lead.z * dz) + radius;
    auto project = [&](Vec3 v) { return ((s.x * v.x) * dx + (v.y * s.y) * dy) + (v.z * s.z) * dz; };
    std::vector<Keyed> keyed;

    sweptCandidates(m, c, dir, length, e, [&](u32 k) {
        const auto& t = data.triangles()[k];
        f32 least = project(data.points()[t[0]]);
        const f32 p1 = project(data.points()[t[1]]);
        const f32 p2 = project(data.points()[t[2]]);

        if (!(p1 - least >= 0.0f)) least = p1;
        if (!(p2 - least >= 0.0f)) least = p2;
        const f32 key = least - base;

        // the binary search (0x8C5673): past a greater key, before a smaller one; an equal (or
        // unordered) key goes where the search meets it
        i32 hi = i32(keyed.size()), lo = -1;
        u32 at = u32(hi);
        if (hi != 0) {
            for (;;) {
                const i32 mid = (hi + lo) >> 1;
                const f32 v = keyed[size_t(mid)].key;
                if (v > key) {
                    hi = mid;
                } else if (key > v) {
                    lo = mid;
                } else {
                    hi = mid;
                    break;
                }

                if (hi == lo + 1) break;
            }

            at = u32(hi);
        }

        keyed.insert(keyed.begin() + at, Keyed{u16(k), key});
    });

    const V4 vB{length * dx, length * dy, dz * length, 0.0f};
    const bool perTriangle = !m.triangleMaterial.empty();
    const Material* material = m.hitMaterial();
    f32 best = std::bit_cast<f32>(0x7F7FFFFFu);  // 0xD25114: the nearest hit's distance
    f32 bestT = 1.0f;
    u32 bestTriangle = 0xFFFF;
    Vec3 bestPoint, bestNormal;
    bool any = false;

    for (const Keyed& kd : keyed) {
        if (kd.key > best) break;
        const u32 k = kd.triangle;
        if (perTriangle) {
            // 0x8C581E: the triangle's own material against the record's materials' masks
            const Material* tm = m.materialOf(k);
            if (!tm) tm = &Material::defaultMaterial();
            if ((q.materialAny & tm->queriesFlags) == 0 || (q.materialAll & tm->queriesFlags) != q.materialAll)
                continue;
        }

        const auto& t = data.triangles()[k];
        const Vec3 a = data.points()[t[0]], bb = data.points()[t[1]], cc = data.points()[t[2]];
        const V4 v0{a.x * s.x, a.y * s.y, a.z * s.z, 0.0f};
        const V4 v1{s.x * bb.x, bb.y * s.y, bb.z * s.z, 0.0f};
        const V4 v2{cc.x * s.x, cc.y * s.y, cc.z * s.z, 0.0f};

        // facing the sweep: ((n.x·dx + n.y·dy) + n.z·dz) at most 0 (a NaN passes), n = e1 × e2
        const f32 e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
        const f32 e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
        const f32 nx = e1y * e2z - e1z * e2y;
        const f32 ny = e1z * e2x - e1x * e2z;
        const f32 nz = e1x * e2y - e1y * e2x;

        if ((nx * dx + ny * dy) + nz * dz > 0.0f) continue;
        const Gjk::TriangleSide tri{{v0, v1, v2}};
        AdvanceOut out;
        if (!conservativeAdvance(tri, 0.0f, V4{}, b, radius, vB, true, 32, out)) continue;
        any = true;
        if (!(bestT > out.t)) continue;
        bestPoint = out.onA;
        bestNormal = out.normal;
        best = length * out.t;
        bestTriangle = k;
        bestT = out.t;
        if (perTriangle) material = m.materialOf(k) ? m.materialOf(k) : &Material::defaultMaterial();
    }

    if (any && hits) {
        ShapeHit h;
        h.point = bestPoint;
        h.normal = bestNormal;
        h.distance = length * bestT;
        h.material = material;
        h.subIndex = bestTriangle == 0xFFFF ? 0xFFFFu : data.originalIndex(bestTriangle);
        hits->push_back(h);
    }

    return any;
}

}  // namespace

bool sweepSphereMesh(const QueryRecord& q, const ShapeMesh& m, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C5230: the sphere's box' half extents max − (max + min) × 0.5
    const SphereDescriptor& d = q.sphere;
    const Vec3 e{d.boxMax.x - (d.boxMax.x + d.boxMin.x) * 0.5f, d.boxMax.y - (d.boxMax.y + d.boxMin.y) * 0.5f,
                 d.boxMax.z - (d.boxMax.z + d.boxMin.z) * 0.5f};
    const Gjk::PointSide b{centre};

    return sweepMesh(m, d.dir, d.length, d.centre, e, b, centre, radius, q, hits);
}

bool sweepCapsuleMesh(const QueryRecord& q, const ShapeMesh& m, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C5D10: the leading end the one further along the direction ((p1 − p0) · d, the packed
    // products summed (y + x) + z: p1 when above 0, else p0)
    const CapsuleDescriptor& d = q.capsule;
    const Vec3 e{d.boxMax.x - (d.boxMax.x + d.boxMin.x) * 0.5f, d.boxMax.y - (d.boxMax.y + d.boxMin.y) * 0.5f,
                 d.boxMax.z - (d.boxMax.z + d.boxMin.z) * 0.5f};
    const V4 dm{d.dir.x, d.dir.y, d.dir.z, 0.0f};
    const V4 pr = (p1 - p0) * dm;
    const V4 sum = (pr.yyyy() + pr.xxxx()) + pr.zzzz();
    const V4 lead = 0.0f < sum.x ? p1 : p0;
    const Gjk::SegmentSide b{p0, p1};

    return sweepMesh(m, d.dir, d.length, d.centre, e, b, lead, radius, q, hits);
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
bool sweepBeyondFarthest(const QueryRecord& q, Vec3 centre, Vec3 boxMin, Vec3 boxMax, f32& length, const Body& b,
                         const QueryHits& hits, bool hit) {
    if (!hit || q.maxHits == 0 || hits.count() != q.maxHits) return false;
    const f32 hx = (boxMax.x - boxMin.x) * 0.5f, hy = (boxMax.y - boxMin.y) * 0.5f, hz = (boxMax.z - boxMin.z) * 0.5f;
    const Aabb& box = b.proxy.aabb;
    const f32 hix = box.max.x + hx, lox = box.min.x - hx;
    const f32 loy = box.min.y - hy, loz = box.min.z - hz;
    const f32 hiy = box.max.y + hy, hiz = box.max.z + hz;
    const f32 cx = (hix + lox) * 0.5f, cy = (hiy + loy) * 0.5f, cz = (hiz + loz) * 0.5f;
    f32 dx = std::fabs(centre.x - cx) - (cx - lox);
    f32 dz = std::fabs(centre.z - cz) - (cz - loz);
    f32 dy = std::fabs(centre.y - cy) - (cy - loy);

    if (-dx >= 0.0f) dx = 0.0f;
    if (-dy >= 0.0f) dy = 0.0f;
    if (-dz >= 0.0f) dz = 0.0f;
    const f32 far = hits.farthest();
    length = far;

    return (dy * dy + dx * dx) + dz * dz >= far * far;
}

bool ignoredBy(const QueryFilter& filter, const Body& b) {
    for (const Entity* e : filter.ignored)
        if (b.entity() == e) return true;
    return false;
}

// The entries' loop the three per-body tests share (0x8D41F0's, 0x8D47F0's, 0x8D3950's): before
// each entry but the first, once full, the cast cut to the farthest hit; each entry the filter
// passes gets `frameTo` (the descriptor into the shape's frame) and `sweep` (the shape's cast,
// with or without a list)
template <class FrameTo, class Sweep>
void sweepEntries(QueryRecord& q, f32& length, Body& b, QueryHits& hits, bool& hit, bool& go, FrameTo&& frameTo,
                  Sweep&& sweep) {
    bool any = false;
    const std::vector<ShapeEntry>& entries = b.entries();

    for (u32 i = 0; i < entries.size(); i++) {
        if (!go) break;
        if (i != 0 && hits.count() != 0 && hits.count() == q.maxHits) length = hits.farthest();
        const ShapeEntry& e = entries[i];
        if (!e.shape) continue;
        if (!entryPasses(q, e)) continue;
        const Transform f = e.transformIn(b.transform());
        frameTo(f);
        if (q.maxHits == 0) {
            any = sweep(*e.shape, nullptr) || any;
            go = !any;
        } else {
            ShapeHits local;
            const bool r = sweep(*e.shape, &local);
            if (r)
                for (const ShapeHit& h : local) hits.insert(h, b, i, f);
            any = any || r;
            go = true;
        }
    }

    if (any) hit = true;
}

// 0x8D47F0
void testSphereBody(QueryRecord& q, Body& b, const QueryFilter& filter, QueryHits& hits, bool& hit, bool& go) {
    if (b.proxy.kind != Body::kStatic && b.proxy.kind != Body::kRigid) return;
    if (!filter.ignored.empty() && ignoredBy(filter, b)) return;
    SphereDescriptor& d = q.sphere;
    if (sweepBeyondFarthest(q, d.centre, d.boxMin, d.boxMax, d.length, b, hits, hit)) return;
    const SphereDescriptor saved = d;  // 0x8CF210
    sweepEntries(
        q, d.length, b, hits, hit, go,
        [&](const Transform& f) {
            // 0x8E1C50
            d.centre = f.rotateInverse(saved.centre - f.t);
            d.dir = f.rotateInverse(saved.dir);
            d.boxMin = {d.centre.x - d.radius, d.centre.y - d.radius, d.centre.z - d.radius};
            d.boxMax = {d.radius + d.centre.x, d.centre.y + d.radius, d.centre.z + d.radius};
        },
        [&](const Shape& s, ShapeHits* out) {
            // 0x8DE7A0 / 0x8DF060: the centre with its w lane cleared
            return sweepSphereShape(q, s, V4{d.centre.x, d.centre.y, d.centre.z, 0.0f}, d.radius, out);
        });
    d = saved;  // (+0x5C .. +0x94: the cuts inside the body undone)
}

// 0x8D3950
void testCapsuleBody(QueryRecord& q, Body& b, const QueryFilter& filter, QueryHits& hits, bool& hit, bool& go) {
    if (b.proxy.kind != Body::kStatic && b.proxy.kind != Body::kRigid) return;
    if (!filter.ignored.empty() && ignoredBy(filter, b)) return;
    CapsuleDescriptor& d = q.capsule;
    if (sweepBeyondFarthest(q, d.centre, d.boxMin, d.boxMax, d.length, b, hits, hit)) return;
    const CapsuleDescriptor saved = d;  // 0x8CF130
    sweepEntries(
        q, d.length, b, hits, hit, go,
        [&](const Transform& f) {
            // 0x8E19F0
            d.centre = f.rotateInverse(saved.centre - f.t);
            d.axis = f.rotateInverse(saved.axis);
            d.dir = f.rotateInverse(saved.dir);
            const f32 h = d.halfLength;
            const f32 ex = std::fabs(h * d.axis.x) + d.radius;
            const f32 ey = std::fabs(d.axis.y * h) + d.radius;
            const f32 ez = std::fabs(d.axis.z * h) + d.radius;

            d.boxMin = {d.centre.x - ex, d.centre.y - ey, d.centre.z - ez};
            d.boxMax = {ex + d.centre.x, ey + d.centre.y, ez + d.centre.z};
        },
        [&](const Shape& s, ShapeHits* out) {
            // 0x8DE290 / 0x8DEF80: the axis' ends centre ∓ axis × h, their w lanes cleared
            const f32 h = d.halfLength;
            const f32 ax = d.axis.x * h, ay = d.axis.y * h, az = d.axis.z * h;
            const V4 p0{d.centre.x - ax, d.centre.y - ay, d.centre.z - az, 0.0f};
            const V4 p1{d.centre.x + ax, d.centre.y + ay, d.centre.z + az, 0.0f};

            return sweepCapsuleShape(q, s, p0, p1, d.radius, out);
        });
    d = saved;  // 0x87D270 (+0x5C .. +0xA4)
}

QueryRecord sweepRecord(u32 maxHits, const QueryFilter& filter) {
    QueryRecord q;
    q.flags = filter.flags;
    q.any = filter.any;
    q.all = filter.all;
    q.materialAny = filter.materialAny;
    q.materialAll = filter.materialAll;
    q.maxHits = maxHits;

    return q;
}

template <class Test>
QueryResult runBodies(QueryRecord& q, const std::vector<Body*>& candidates, const QueryFilter& filter, Test&& test) {
    QueryHits hits(q.maxHits);
    bool hit = false, go = true;
    for (Body* b : candidates) {
        if (!go) break;
        test(q, *b, filter, hits, hit, go);
    }

    QueryResult r;
    r.hit = hit;
    r.hits = hits.inOrder();
    return r;
}

// The broadphase's candidates for a swept box (the segment from `c` along `dir` × `length`, its
// half extents `e`)
std::vector<Body*> sweepCandidates(const World& world, const QueryRecord& q, Vec3 c, Vec3 dir, f32 length, Vec3 e) {
    const Vec3 end{c.x + dir.x * length, c.y + dir.y * length, c.z + dir.z * length};
    const Aabb box{{std::min(c.x, end.x), std::min(c.y, end.y), std::min(c.z, end.z)},
                   {std::max(c.x, end.x), std::max(c.y, end.y), std::max(c.z, end.z)}};
    std::vector<Body*> out;

    for (Body* b : world.broadPhase().proxies())
        if (proxyAnswers(q, *b, box, e)) out.push_back(b);
    return out;
}

}  // namespace

SphereDescriptor sphereDescriptor(Vec3 centre, f32 radius, Vec3 dir, f32 length) {
    // 0x87DCB0: the box the centre ∓ the radius
    SphereDescriptor d;
    d.dir = dir;
    d.length = length;
    d.radius = radius;
    d.centre = centre;
    d.boxMin = {centre.x - radius, centre.y - radius, centre.z - radius};
    d.boxMax = {centre.x + radius, centre.y + radius, centre.z + radius};

    return d;
}

CapsuleDescriptor capsuleDescriptor(Vec3 centre, Vec3 axis, f32 halfLength, f32 radius, Vec3 dir, f32 length) {
    // 0x87D810: the box the centre ∓ (|axis × h| + r) per axis
    CapsuleDescriptor d;
    d.dir = dir;
    d.length = length;
    d.centre = centre;
    d.axis = axis;
    d.halfLength = halfLength;
    d.radius = radius;
    const f32 ez = std::fabs(axis.z * halfLength) + radius;
    const f32 ex = std::fabs(axis.x * halfLength) + radius;
    const f32 ey = std::fabs(axis.y * halfLength) + radius;

    d.boxMin = {centre.x - ex, centre.y - ey, centre.z - ez};
    d.boxMax = {centre.x + ex, centre.y + ey, centre.z + ez};
    return d;
}

QueryResult castSphereBodies(const std::vector<Body*>& candidates, const SphereDescriptor& sphere, u32 maxHits,
                             const QueryFilter& filter) {
    // 0x8D7CA0's loop of 0x8D47F0
    QueryRecord q = sweepRecord(maxHits, filter);
    q.sphere = sphere;
    return runBodies(q, candidates, filter, testSphereBody);
}

QueryResult castCapsuleBodies(const std::vector<Body*>& candidates, const CapsuleDescriptor& capsule, u32 maxHits,
                              const QueryFilter& filter) {
    // 0x8D76D0's loop of 0x8D3950
    QueryRecord q = sweepRecord(maxHits, filter);
    q.capsule = capsule;
    return runBodies(q, candidates, filter, testCapsuleBody);
}

QueryResult castSphereWorld(const World& world, const SphereDescriptor& sphere, u32 maxHits,
                            const QueryFilter& filter) {
    // 0x8D6250: the broadphase's walk with the sphere's box (+0x80)
    const QueryRecord q = sweepRecord(maxHits, filter);
    const Vec3 e{(sphere.boxMax.x - sphere.boxMin.x) * 0.5f, (sphere.boxMax.y - sphere.boxMin.y) * 0.5f,
                 (sphere.boxMax.z - sphere.boxMin.z) * 0.5f};

    return castSphereBodies(sweepCandidates(world, q, sphere.centre, sphere.dir, sphere.length, e), sphere, maxHits,
                            filter);
}

QueryResult castCapsuleWorld(const World& world, const CapsuleDescriptor& capsule, u32 maxHits,
                             const QueryFilter& filter) {
    // 0x8D5DC0: the broadphase's walk with the capsule's box (+0x90)
    const QueryRecord q = sweepRecord(maxHits, filter);
    const Vec3 e{(capsule.boxMax.x - capsule.boxMin.x) * 0.5f, (capsule.boxMax.y - capsule.boxMin.y) * 0.5f,
                 (capsule.boxMax.z - capsule.boxMin.z) * 0.5f};

    return castCapsuleBodies(sweepCandidates(world, q, capsule.centre, capsule.dir, capsule.length, e), capsule,
                             maxHits, filter);
}

namespace {

constexpr f32 kSlowest = 1e-4f;       // 0xD25064 (0x38D1B717): the speed² under which a body isn't cast
constexpr f32 kMargin = 1.1111112f;   // 0xCB3428 (0x3F8E38E4): the motion's allowance for a small shape

}  // namespace

std::vector<ContactQuery> CcdPass::casts(const RigidBody& rb, f32 h) {
    // 0x90E760 for one body of the set: the velocity (+0x140) of this step
    std::vector<ContactQuery> out;
    const Vec3 v = rb.linearVelocity;
    const f32 speed2 = (v.x * v.x + v.y * v.y) + v.z * v.z;

    if (kSlowest > speed2) return out;
    const f32 speed = std::sqrt(speed2);
    const f32 inv = 1.0f / speed;
    const Vec3 dir{v.x * inv, v.y * inv, v.z * inv};
    const f32 length = h * speed;  // the motion of this step
    const f32 margin = length * kMargin;
    const Transform& t = rb.transform();

    for (const ShapeEntry& e : rb.entries()) {
        if (!e.shape || !(e.flags & ShapeEntry::Flag10)) continue;
        const Transform local = e.local ? *e.local : Transform{};
        ContactQuery q;
        q.masks = FilterMasks{e.group, e.rules, e.localGroup, e.localRules};
        q.entity = rb.entity();
        q.material = e.shape->hitMaterial();  // the record's +0x30 / +0x38: the shape's material masks
        if (e.shape->type() == Shape::kSphere) {
            // a sphere whose radius is under the margin: its centre in the world
            const f32 radius = static_cast<const ShapeSphere&>(*e.shape).radius;
            if (!(radius <= margin && margin != radius)) continue;
            q.kind = ContactQuery::Kind::Sphere;
            q.sphere = sphereDescriptor(t.apply(local.t), radius, dir, length);
        } else if (e.shape->type() == Shape::kCapsule) {
            // a capsule whose reach along the motion, |axis·dir|·h + r, is under it
            const auto& cap = static_cast<const ShapeCapsule&>(*e.shape);
            const Vec3 axis = t.rotate(local.y);
            const f32 along = dotYXZ(axis, dir);

            if (!(std::fabs(along * cap.halfLength) + cap.radius < margin)) continue;
            q.kind = ContactQuery::Kind::Capsule;
            q.capsule = capsuleDescriptor(t.apply(local.t), axis, cap.halfLength, cap.radius, dir, length);
        } else if (e.shape->type() == Shape::kBox) {
            // 0x90EB82: the entry's frame in the world (the local rotation through the body's,
            // 0x8E8540), the reach Σ|he·(axis·dir)| (each axis·dir summed (y + x) + z, the terms
            // (he.y·|a1| + he.x·|a0|) + he.z·|a2|) under the margin; then the descriptor 0x87CD10
            const Vec3 he = static_cast<const ShapeBox&>(*e.shape).halfExtents;

            // (an entry without a local transform goes through 0x8E8540 with the identity all the
            // same: unlike the narrowphase's frames, no shortcut: a -0 of the body's rows becomes +0)
            const Transform frame{t.rotate(local.x), t.rotate(local.y), t.rotate(local.z), t.apply(local.t)};
            const f32 a0 = std::fabs(dotYXZ(frame.x, dir)), a1 = std::fabs(dotYXZ(frame.y, dir)),
                      a2 = std::fabs(dotYXZ(frame.z, dir));

            if (!((he.y * a1 + he.x * a0) + he.z * a2 < margin)) continue;
            q.kind = ContactQuery::Kind::Box;
            q.box = boxDescriptor(frame, he, dir, length);
        } else {
            continue;
        }

        out.push_back(q);
    }

    return out;
}

void CcdPass::run() {
    // 0x90E760: the set walked in order (S+0x7C)
    for (Body* body : world_.ccdBodies()) {
        if (!body->proxy.movable()) continue;
        auto& rb = static_cast<RigidBody&>(*body);
        for (const ContactQuery& q : casts(rb, h_)) {
            // 0x90E4F0: each contact with another body makes a constraint, in the entity's list
            // when both bodies are of one entity, else in the world's
            const std::vector<ContactHit> hits = runContactQuery(world_, q);
            const bool trace = Gear::traceOn(Gear::Channel::Ccd);  // debug: each constraint made
            if (trace && hits.size() >= q.maxHits / 2)
                Gear::trace(Gear::Channel::Ccd, "ccd %s: a query of %zu hits (the limit is %u)\n",
                            body->entity()->name().c_str(), hits.size(), q.maxHits);
            for (const ContactHit& hit : hits) {
                if (hit.body == body) continue;
                auto c = std::make_unique<CcdConstraint>(*body, *hit.body, hit.point, hit.normal, hit.depth);
                Constraint* made;
                if (body->entity() == hit.body->entity())
                    made = &body->entity()->addConstraint(std::move(c));
                else
                    made = &world_.addConstraint(std::move(c));
                made_.push_back(made);
                if (trace) {
                    const Vec3 v = rb.linearVelocity;
                    Gear::trace(
                        Gear::Channel::Ccd, "ccd %s x %s: depth %.4f n (%.3f %.3f %.3f) v %.2f at (%.3f %.3f %.3f)\n",
                        body->entity()->name().c_str(), hit.body->entity()->name().c_str(), hit.depth, hit.normal.x,
                        hit.normal.y, hit.normal.z, std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z), rb.transform().t.x,
                        rb.transform().t.y, rb.transform().t.z);
                }
            }
        }
    }
}

void CcdPass::removeConstraints() {
    // 0x90E700: out of the entity's list or the world's, then freed
    for (Constraint* c : made_) {
        if (c->bodyA->entity() == c->bodyB->entity())
            c->bodyA->entity()->removeConstraint(*c);
        else
            world_.removeConstraint(*c);
    }

    made_.clear();
}

}  // namespace LyN::MotionLibrary
