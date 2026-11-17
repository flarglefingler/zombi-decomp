#include "MotionLibrary/Queries/world_query.h"

#include <algorithm>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/overlap_tests.h"
#include "MotionLibrary/Queries/query_filter.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/MotWorld.h"

namespace LyN::MotionLibrary {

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
