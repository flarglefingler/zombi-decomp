#include "MotionLibrary/Queries/WorldQuery.h"

#include <algorithm>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Collision/Overlaps.h"

// WorldQuery (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   world_query.cpp                   (no class of its own)
//   world_overlaps.cpp                (no class of its own)

namespace LyN::MotionLibrary {

void QueryHits::insert(const ShapeHit& h, Body& body, u32 entry, const Transform& f) {
    // 0x8E0A30
    const f32 d = h.distance;
    u32 slot;
    const bool wasFull = full();

    if (wasFull) {
        slot = order_.back();
        if (!(slots_[slot].distance > d)) return;  // only a strictly nearer hit replaces the farthest
    } else {
        slot = u32(slots_.size());
        slots_.emplace_back();
    }

    QueryHit& q = slots_[slot];
    q.entity = body.entity();
    q.body = &body;
    q.entry = entry;
    q.subIndex = h.subIndex;
    q.material = h.material;
    q.position = f.apply(h.point);
    q.normal = f.rotate(h.normal);
    q.distance = d;

    // the first kept hit no nearer than it (an equal distance goes before)
    if (wasFull) order_.pop_back();
    i32 lo = -1, hi = i32(order_.size());
    while (hi != lo + 1) {
        const i32 mid = (hi + lo) >> 1;
        if (slots_[order_[size_t(mid)]].distance >= d)
            hi = mid;
        else
            lo = mid;
    }

    order_.insert(order_.begin() + hi, u16(slot));
}

std::vector<QueryHit> QueryHits::inOrder() const {
    // 0x8D9030 / 0x8D91F0
    std::vector<QueryHit> out;
    out.reserve(order_.size());
    for (u16 i : order_) out.push_back(slots_[i]);

    return out;
}

namespace {

// 0x8DFA30: a full list and a body no nearer than its farthest hit; the cast shortened to that hit
bool beyondFarthest(QueryRecord& q, const Body& b, const QueryHits& hits, bool hit) {
    // (an any-hit test stops at its first hit, so it never gets here with one: 0x8D2C50)
    if (!hit || q.maxHits == 0 || hits.count() != q.maxHits) return false;
    const Aabb& box = b.proxy.aabb;
    const Vec3 o = q.ray.origin;
    const f32 cx = (box.max.x + box.min.x) * 0.5f, cy = (box.max.y + box.min.y) * 0.5f,
              cz = (box.max.z + box.min.z) * 0.5f;
    f32 dx = std::fabs(o.x - cx) - (cx - box.min.x);
    f32 dy = std::fabs(o.y - cy) - (cy - box.min.y);
    f32 dz = std::fabs(o.z - cz) - (cz - box.min.z);

    if (-dx >= 0.0f) dx = 0.0f;
    if (-dy >= 0.0f) dy = 0.0f;
    if (-dz >= 0.0f) dz = 0.0f;
    const f32 far = hits.farthest();
    q.ray.length = far;

    return (dy * dy + dx * dx) + dz * dz >= far * far;
}

// 0x8D41F0: a candidate body against the record's ray
void testRayBody(QueryRecord& q, Body& b, const QueryFilter& filter, QueryHits& hits, bool& hit, bool& go) {
    if (!filter.ignored.empty())
        for (const Entity* e : filter.ignored)
            if (b.entity() == e) return;
    if (beyondFarthest(q, b, hits, hit)) return;
    if (b.proxy.kind != Body::kStatic && b.proxy.kind != Body::kRigid) return;  // (cloth, 0x90F2F0: none in the data)
    const RayDescriptor saved = q.ray;  // 0x8CF1C0
    bool any = false;
    const std::vector<ShapeEntry>& entries = b.entries();

    for (u32 i = 0; i < entries.size(); i++) {
        if (!go) break;
        if (i != 0 && hits.count() != 0 && hits.count() == q.maxHits) q.ray.length = hits.farthest();
        const ShapeEntry& e = entries[i];
        if (!e.shape) continue;
        if (!entryPasses(q, e)) continue;

        // the ray in the shape's frame (the shape's world frame: its local one through the body's)
        const Transform f = e.transformIn(b.transform());
        q.ray.origin = f.rotateInverse(saved.origin - f.t);
        q.ray.dir = f.rotateInverse(saved.dir);
        if (q.maxHits == 0) {
            any = e.shape->anyRayHit(q) || any;
            go = !any;
        } else {
            // 0x8DE6E0
            ShapeHits local;
            const bool r = e.shape->castRay(q, local);
            if (r)
                for (const ShapeHit& h : local) hits.insert(h, b, i, f);
            any = any || r;
            go = true;
        }
    }

    q.ray = saved;
    if (any) hit = true;
}

}  // namespace

namespace {

// 0x87D990's record (0x87CC00)
QueryRecord rayRecord(Vec3 origin, Vec3 dir, f32 length, u32 maxHits, const QueryFilter& filter) {
    QueryRecord q;
    q.flags = filter.flags;
    q.any = filter.any;
    q.all = filter.all;
    q.materialAny = filter.materialAny;
    q.materialAll = filter.materialAll;
    q.maxHits = maxHits;
    q.ray = {dir, length, origin};

    return q;
}

}  // namespace

QueryResult castRayWorld(const World& world, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                         const QueryFilter& filter) {
    // 0x8D60E0: the candidates (0x8DAA20), then 0x8D7AD0 -> 0x8D2C50
    QueryRecord q = rayRecord(origin, dir, length, maxHits, filter);
    const Vec3 end{origin.x + dir.x * length, origin.y + dir.y * length, origin.z + dir.z * length};
    const Aabb box{{std::min(origin.x, end.x), std::min(origin.y, end.y), std::min(origin.z, end.z)},
                   {std::max(origin.x, end.x), std::max(origin.y, end.y), std::max(origin.z, end.z)}};
    std::vector<Body*> candidates;

    for (Body* b : world.broadPhase().proxies())
        if (proxyAnswers(q, *b, box, Vec3{})) candidates.push_back(b);
    return castRayBodies(candidates, origin, dir, length, maxHits, filter);
}

QueryResult castRayBodies(const std::vector<Body*>& candidates, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                          const QueryFilter& filter) {
    // 0x8D2C50: each candidate while the any-hit test hasn't hit, then the hits in order (0x8D9030)
    QueryRecord q = rayRecord(origin, dir, length, maxHits, filter);
    QueryHits hits(maxHits);
    bool hit = false, go = true;

    for (Body* b : candidates) {
        if (!go) break;
        testRayBody(q, *b, filter, hits, hit, go);
    }

    QueryResult r;
    r.hit = hit;
    r.hits = hits.inOrder();
    return r;
}

namespace {

// The overlap queries' shared run (0x8D8250 -> 0x8D70E0 for the world, 0x8D8E80 for a given list, then
// 0x8D5640 per body): the query's shape `shape` at `frame` against each candidate proxy whose query
// flags answer and whose box meets the shape's (0x8D8E80 and the broadphase's box walk), a static or
// rigid body only, its entity out of the ignore list, each shape entry that passes the filter
// (0x8DF570, 0x889050) tested in its world frame with the pair's vt+8 (overlapShapesQuery,
// 0x8DEAF0 with query flag 8 clear), one record per intersecting entry (0x8D98C0) in discovery
// order, stopping at maxHits.
// [I, T201] Contact-report flag 8 and the pairs' tests of the mesh with a capsule or a hull (no
// query has either shape) are not implemented. The explosion caller uses flags 0; its result
// consumes bodies, not contact points.
QueryResult overlapShape(const std::vector<Body*>& candidates, const Shape& shape, const Transform& frame, u32 maxHits,
                         const QueryFilter& filter) {
    QueryRecord q;
    q.flags = filter.flags;
    q.any = filter.any;
    q.all = filter.all;
    q.materialAny = filter.materialAny;
    q.materialAll = filter.materialAll;
    const Aabb box = shape.aabb(frame);
    QueryResult result;

    // [I] The broadphase tree's discovery order remains T52. Use the existing
    // proxy order, as casts do; a full overlap list can therefore select different bodies.
    for (Body* body : candidates) {
        if (!proxyAnswers(q, *body, box, {})) continue;
        if (body->proxy.kind != Body::kStatic && body->proxy.kind != Body::kRigid) continue;
        if (std::find(filter.ignored.begin(), filter.ignored.end(), body->entity()) != filter.ignored.end()) continue;
        const auto& entries = body->entries();
        for (u32 i = 0; i < entries.size(); ++i) {
            const ShapeEntry& entry = entries[i];
            if (!entry.shape || !entryPasses(q, entry)) continue;
            CollisionPair pair{Frame::from(frame),
                               Frame::from(entry.transformIn(body->transform())),
                               &shape,
                               entry.shape.get(),
                               false,
                               false};

            // The pair's vt+8 (0x8DEAF0): sphere/box vtable 0xCB313C, sphere/capsule 0xCB3150, box/mesh
            // 0xCB327C, sphere/mesh 0xCB30D8; the query's material masks go to the mesh's. The zones' mesh
            // tests (vt+4) remain T60; no AABB substitute is used.
            if (!overlapShapesQuery(pair, q.materialAny, q.materialAll)) continue;
            result.hit = true;
            if (!maxHits) return result;
            QueryHit hit;
            hit.entity = body->entity();
            hit.body = body;
            hit.entry = i;
            hit.material = entry.shape->material;
            result.hits.push_back(hit);  // 0x8D98C0: body/entry, no contact point
            if (result.hits.size() == maxHits) return result;
        }
    }

    return result;
}

}  // namespace

// 0x880EA0 / 0x880650 -> 0x8D66F0 -> 0x8D5640 -> 0x8DEAF0, the sphere at `centre`
QueryResult overlapSphereWorld(const World& world, Vec3 centre, f32 radius, u32 maxHits, const QueryFilter& filter) {
    ShapeSphere sphere(radius);
    Transform frame;
    frame.t = centre;
    return overlapShape(world.broadPhase().proxies(), sphere, frame, maxHits, filter);
}

// 0x881160 -> 0x880AC0 (the shape record 0x880530): a box (half extents, in the frame) against the
// world's bodies
QueryResult overlapBoxWorld(const World& world, const Transform& frame, Vec3 halfExtents, u32 maxHits,
                            const QueryFilter& filter) {
    ShapeBox box(halfExtents);
    return overlapShape(world.broadPhase().proxies(), box, frame, maxHits, filter);
}

// 0x8812B0 -> 0x880AC0 (the body list, mode 2 of 0x8D8250): the same against the given bodies only
QueryResult overlapBoxBodies(const std::vector<Body*>& candidates, const Transform& frame, Vec3 halfExtents,
                             u32 maxHits, const QueryFilter& filter) {
    ShapeBox box(halfExtents);
    return overlapShape(candidates, box, frame, maxHits, filter);
}

}  // namespace LyN::MotionLibrary
