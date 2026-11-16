#include "MotionLibrary/Queries/world_query.h"

#include <algorithm>
#include <cmath>

#include "MotionLibrary/body.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/Queries/query_filter.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/world.h"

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

}  // namespace LyN::MotionLibrary
