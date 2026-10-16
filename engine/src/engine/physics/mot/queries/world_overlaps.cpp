#include "mot/queries/world_query.h"

#include <algorithm>

#include "mot/body.h"
#include "mot/collision/overlap_tests.h"
#include "mot/queries/query_filter.h"
#include "mot/shapes/shape_sphere.h"
#include "mot/world.h"

namespace mot {

// 0x880EA0 / 0x880650 -> 0x8D66F0 -> 0x8D5640 -> 0x8DEAF0. With query flag 8
// clear, ask the same pair algorithm's overlap test used by the phantom bodies,
// append one record per intersecting shape, and stop when maxHits is reached.
// Discovery order is retained; unlike casts, overlaps are not distance-sorted.
// [I, T201] Contact-report flag 8 and mesh/type-7 pairs are not implemented.
// The explosion caller uses flags 0; its result consumes bodies, not contact points.
QueryResult overlapSphereWorld(const World& world, Vec3 centre, f32 radius, u32 maxHits,
                               const QueryFilter& filter) {
    QueryRecord q;
    q.flags = filter.flags;
    q.any = filter.any;
    q.all = filter.all;
    q.materialAny = filter.materialAny;
    q.materialAll = filter.materialAll;
    ShapeSphere sphere(radius);
    Transform frame;
    frame.t = centre;
    const Aabb box = sphere.aabb(frame);
    QueryResult result;
    // [I] The broadphase tree's discovery order remains T52. Use the existing
    // proxy order, as casts do; a full overlap list can therefore select different bodies.
    for (Body* body : world.broadPhase().proxies()) {
        if (!proxyAnswers(q, *body, box, {})) continue;
        if (body->proxy.kind != Body::Static && body->proxy.kind != Body::Rigid) continue;
        if (std::find(filter.ignored.begin(), filter.ignored.end(), body->entity()) != filter.ignored.end()) continue;
        const auto& entries = body->entries();
        for (u32 i = 0; i < entries.size(); ++i) {
            const ShapeEntry& entry = entries[i];
            if (!entry.shape || !entryPasses(q, entry)) continue;
            CollisionPair pair{Frame::from(frame), Frame::from(entry.transformIn(body->transform())),
                               &sphere, entry.shape.get(), false, false};
            // The pair's vt+8 wrapper 0x91ACD0 forwards to its vt+4 overlap test.
            // Sphere/box vtable 0xCB313C, sphere/capsule 0xCB3150.
            // Mesh/type-7 overlap tests remain T60; no AABB substitute is used.
            if (!overlapShapes(pair)) continue;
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

}  // namespace mot
