// The world's sweeps (docs/formats/motion_library.md 9.2, 9.3): a sphere (0x87DCB0 -> 0x87D5E0,
// run by 0x8D6250 -> 0x8D7CA0 -> 0x8D47F0) or a capsule (0x87D810 -> 0x87D3E0, run by 0x8D5DC0 ->
// 0x8D76D0 -> 0x8D3950) against the candidate bodies, as the ray (MotionLibrary/Queries/world_query.cpp)
// but for the kind tested first, the early-out against the body's box widened by the swept
// shape's (0x8DFB90, 0x8DF870), the descriptor's save and restore (0x8CF210, 0x8CF130 /
// 0x87D270) and the shape's frame (0x8E1C50, 0x8E19F0: the centre, the axis and the direction
// through the inverse rotation, the box about the new centre).
#include <algorithm>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/query_filter.h"
#include "MotionLibrary/Queries/sweep_shapes.h"
#include "MotionLibrary/Queries/world_query.h"
#include "MotionLibrary/MotWorld.h"

namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
