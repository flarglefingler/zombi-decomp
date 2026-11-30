#include "MotionLibrary/Queries/WorldQuery.h"

#include <algorithm>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Collision/Overlaps.h"

// WorldQuery (source): the queries a world answers, each against the bodies whose broadphase proxy answers.
//   QueryHits           the hits a query keeps, nearest first (0x8E0A30), and the result list (0x8D9030)
//   castRayWorld,
//   castRayBodies       a ray cast against the world's bodies or a given list of them (0x8D60E0, 0x8D2C50 / 0x8D41F0)
//   overlapSphereWorld,
//   overlapBoxWorld,
//   overlapBoxBodies    a stationary sphere or box against the bodies, one record per intersecting shape (0x8D8250)
// The sphere and capsule sweeps are in Sweeps.cpp.
// Was: world_query.cpp (hits and ray casts), world_overlaps.cpp (overlaps).
// Specified in docs/formats/motion_library.md 9.

namespace LyN::MotionLibrary {

void QueryHits::insert(const ShapeHit& hit, Body& body, u32 entry, const Transform& frame) {
    // 0x8E0A30
    const f32 distance = hit.distance;
    u32 slot;
    const bool wasFull = full();

    if (wasFull) {
        slot = order_.back();
        if (!(slots_[slot].distance > distance)) return;  // only a strictly nearer hit replaces the farthest
    } else {
        slot = u32(slots_.size());
        slots_.emplace_back();
    }

    QueryHit& stored = slots_[slot];
    stored.entity = body.entity();
    stored.body = &body;
    stored.entry = entry;
    stored.subIndex = hit.subIndex;
    stored.material = hit.material;
    stored.position = frame.apply(hit.point);
    stored.normal = frame.rotate(hit.normal);
    stored.distance = distance;

    // the first kept hit no nearer than it (an equal distance goes before)
    if (wasFull) order_.pop_back();
    i32 lower = -1;
    i32 upper = i32(order_.size());
    while (upper != lower + 1) {
        const i32 middle = (upper + lower) >> 1;
        if (slots_[order_[size_t(middle)]].distance >= distance)
            upper = middle;
        else
            lower = middle;
    }

    order_.insert(order_.begin() + upper, u16(slot));
}

std::vector<QueryHit> QueryHits::inOrder() const {
    // 0x8D9030 / 0x8D91F0
    std::vector<QueryHit> ordered;
    ordered.reserve(order_.size());
    for (u16 slot : order_) ordered.push_back(slots_[slot]);

    return ordered;
}

namespace {

// 0x8DFA30: a full list and a body no nearer than its farthest hit; the cast shortened to that hit
bool beyondFarthest(QueryRecord& record, const Body& body, const QueryHits& hits, bool hit) {
    // (an any-hit test stops at its first hit, so it never gets here with one: 0x8D2C50)
    if (!hit || record.maxHits == 0 || hits.count() != record.maxHits) return false;
    const Aabb& box = body.proxy.aabb;
    const Vec3 origin = record.ray.origin;
    const f32 centreX = (box.max.x + box.min.x) * 0.5f;
    const f32 centreY = (box.max.y + box.min.y) * 0.5f;
    const f32 centreZ = (box.max.z + box.min.z) * 0.5f;

    // how far the origin is outside the box along each axis (an axis it is inside of counts 0)
    f32 gapX = std::fabs(origin.x - centreX) - (centreX - box.min.x);
    f32 gapY = std::fabs(origin.y - centreY) - (centreY - box.min.y);
    f32 gapZ = std::fabs(origin.z - centreZ) - (centreZ - box.min.z);

    if (-gapX >= 0.0f) gapX = 0.0f;
    if (-gapY >= 0.0f) gapY = 0.0f;
    if (-gapZ >= 0.0f) gapZ = 0.0f;
    const f32 farthest = hits.farthest();
    record.ray.length = farthest;

    return (gapY * gapY + gapX * gapX) + gapZ * gapZ >= farthest * farthest;
}

// 0x8D41F0: a candidate body against the record's ray
void testRayBody(QueryRecord& record, Body& body, const QueryFilter& filter, QueryHits& hits, bool& hit, bool& go) {
    if (!filter.ignored.empty()) {
        for (const Entity* ignoredEntity : filter.ignored)
            if (body.entity() == ignoredEntity) return;
    }

    if (beyondFarthest(record, body, hits, hit)) return;
    if (body.proxy.kind != Body::kStatic && body.proxy.kind != Body::kRigid)
        return;  // (cloth, 0x90F2F0: none in the data)
    const RayDescriptor savedRay = record.ray;  // 0x8CF1C0
    bool anyHit = false;
    const std::vector<ShapeEntry>& entries = body.entries();

    for (u32 i = 0; i < entries.size(); i++) {
        if (!go) break;
        if (i != 0 && hits.count() != 0 && hits.count() == record.maxHits) record.ray.length = hits.farthest();
        const ShapeEntry& entry = entries[i];
        if (!entry.shape) continue;
        if (!entryPasses(record, entry)) continue;

        // the ray in the shape's frame (the shape's world frame: its local one through the body's)
        const Transform frame = entry.transformIn(body.transform());
        record.ray.origin = frame.rotateInverse(savedRay.origin - frame.t);
        record.ray.dir = frame.rotateInverse(savedRay.dir);
        if (record.maxHits == 0) {
            anyHit = entry.shape->anyRayHit(record) || anyHit;
            go = !anyHit;
        } else {
            // 0x8DE6E0
            ShapeHits localHits;
            const bool castHit = entry.shape->castRay(record, localHits);
            if (castHit)
                for (const ShapeHit& shapeHit : localHits) hits.insert(shapeHit, body, i, frame);
            anyHit = anyHit || castHit;
            go = true;
        }
    }

    record.ray = savedRay;
    if (anyHit) hit = true;
}

}  // namespace

namespace {

// 0x87D990's record (0x87CC00)
QueryRecord rayRecord(Vec3 origin, Vec3 dir, f32 length, u32 maxHits, const QueryFilter& filter) {
    QueryRecord record;
    record.flags = filter.flags;
    record.any = filter.any;
    record.all = filter.all;
    record.materialAny = filter.materialAny;
    record.materialAll = filter.materialAll;
    record.maxHits = maxHits;
    record.ray = {dir, length, origin};

    return record;
}

}  // namespace

QueryResult castRayWorld(const World& world, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                         const QueryFilter& filter) {
    // 0x8D60E0: the candidates (0x8DAA20), then 0x8D7AD0 -> 0x8D2C50
    // The broadphase's segment walk (vt+0x40, 0x8DAA20) with no extents, the tree brought up to date as the engine's
    // query run does (0x6446D0): the proxies the segment meets, in the tree's order
    const QueryRecord record = rayRecord(origin, dir, length, maxHits, filter);
    std::vector<Body*> candidates;
    KdFilter walkFilter;
    walkFilter.flags = record.flags;
    walkFilter.any = record.any;

    world.broadPhase().flush();
    world.broadPhase().walkSegment(origin, dir, length, walkFilter, Vec3{}, Vec3{}, candidates);
    return castRayBodies(candidates, origin, dir, length, maxHits, filter);
}

QueryResult castRayEntityBodies(const std::vector<Body*>& bodies, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                                const QueryFilter& filter) {
    // 0x8D7AD0 for the kind 2: each body (0x8D8740) whose proxy answers the query flags and whose box the ray meets
    // goes to the per-body test (0x8D41F0); [I] the box test is the world cast's (the ray's own box against the
    // proxy's) in place of 0x8D8740's segment-against-box one: a body the finer test turns away has no shape the
    // ray can hit
    QueryRecord record = rayRecord(origin, dir, length, maxHits, filter);
    const Vec3 end{origin.x + dir.x * length, origin.y + dir.y * length, origin.z + dir.z * length};
    const Aabb box{{std::min(origin.x, end.x), std::min(origin.y, end.y), std::min(origin.z, end.z)},
                   {std::max(origin.x, end.x), std::max(origin.y, end.y), std::max(origin.z, end.z)}};
    std::vector<Body*> candidates;

    for (Body* body : bodies)
        if (proxyAnswers(record, *body, box, Vec3{})) candidates.push_back(body);
    return castRayBodies(candidates, origin, dir, length, maxHits, filter);
}

QueryResult castRayBodies(const std::vector<Body*>& candidates, Vec3 origin, Vec3 dir, f32 length, u32 maxHits,
                          const QueryFilter& filter) {
    // 0x8D2C50: each candidate while the any-hit test hasn't hit, then the hits in order (0x8D9030)
    QueryRecord record = rayRecord(origin, dir, length, maxHits, filter);
    QueryHits hits(maxHits);
    bool hit = false;
    bool go = true;

    for (Body* body : candidates) {
        if (!go) break;
        testRayBody(record, *body, filter, hits, hit, go);
    }

    QueryResult result;
    result.hit = hit;
    result.hits = hits.inOrder();
    return result;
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
    QueryRecord record;
    record.flags = filter.flags;
    record.any = filter.any;
    record.all = filter.all;
    record.materialAny = filter.materialAny;
    record.materialAll = filter.materialAll;
    const Aabb box = shape.aabb(frame);
    QueryResult result;

    // The candidates come in the broadphase tree's order (the world's: its box walk; a given list: its own)
    for (Body* body : candidates) {
        if (!proxyAnswers(record, *body, box, {})) continue;
        if (body->proxy.kind != Body::kStatic && body->proxy.kind != Body::kRigid) continue;
        if (std::find(filter.ignored.begin(), filter.ignored.end(), body->entity()) != filter.ignored.end()) continue;
        const auto& entries = body->entries();
        for (u32 i = 0; i < entries.size(); ++i) {
            const ShapeEntry& entry = entries[i];
            if (!entry.shape || !entryPasses(record, entry)) continue;
            CollisionPair pair{Frame::from(frame),
                               Frame::from(entry.transformIn(body->transform())),
                               &shape,
                               entry.shape.get(),
                               false,
                               false};

            // The pair's vt+8 (0x8DEAF0): sphere/box vtable 0xCB313C, sphere/capsule 0xCB3150, box/mesh
            // 0xCB327C, sphere/mesh 0xCB30D8; the query's material masks go to the mesh's. The zones' mesh
            // tests (vt+4) remain T60; no AABB substitute is used.
            if (!overlapShapesQuery(pair, record.materialAny, record.materialAll)) continue;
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

namespace {

// 0x8D70E0: the broadphase's box walk (vt+0x44, 0x9132D0) with the shape's box, the tree brought up to date as the
// engine's query run does (0x6446D0): the proxies it meets, in the tree's order
std::vector<Body*> worldCandidates(const World& world, const Aabb& box, const QueryFilter& filter) {
    std::vector<Body*> candidates;
    KdFilter walkFilter;
    walkFilter.flags = filter.flags;
    walkFilter.any = filter.any;

    world.broadPhase().flush();
    world.broadPhase().walkBox(box, walkFilter, candidates);
    return candidates;
}

}  // namespace

// 0x880EA0 / 0x880650 -> 0x8D66F0 -> 0x8D5640 -> 0x8DEAF0, the sphere at `centre`
QueryResult overlapSphereWorld(const World& world, Vec3 centre, f32 radius, u32 maxHits, const QueryFilter& filter) {
    ShapeSphere sphere(radius);
    Transform frame;
    frame.t = centre;
    return overlapShape(worldCandidates(world, sphere.aabb(frame), filter), sphere, frame, maxHits, filter);
}

// 0x881160 -> 0x880AC0 (the shape record 0x880530): a box (half extents, in the frame) against the
// world's bodies
QueryResult overlapBoxWorld(const World& world, const Transform& frame, Vec3 halfExtents, u32 maxHits,
                            const QueryFilter& filter) {
    ShapeBox box(halfExtents);
    return overlapShape(worldCandidates(world, box.aabb(frame), filter), box, frame, maxHits, filter);
}

// 0x8812B0 -> 0x880AC0 (the body list, mode 2 of 0x8D8250): the same against the given bodies only
QueryResult overlapBoxBodies(const std::vector<Body*>& candidates, const Transform& frame, Vec3 halfExtents,
                             u32 maxHits, const QueryFilter& filter) {
    ShapeBox box(halfExtents);
    return overlapShape(candidates, box, frame, maxHits, filter);
}

}  // namespace LyN::MotionLibrary
