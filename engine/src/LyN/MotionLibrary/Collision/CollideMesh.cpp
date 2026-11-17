#include "MotionLibrary/Collision/CollideMesh.h"

#include <utility>
#include <vector>
#include <cmath>

#include "MotionLibrary/Collision/CollideTriangle.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

// CollideMesh (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_mesh_box.cpp               (no class of its own)
//   collide_mesh_capsule.cpp           (no class of its own)
//   collide_mesh_hull.cpp              (no class of its own)
//   collide_mesh_sphere.cpp            (no class of its own)
//   mesh_patch_filter.cpp              (no class of its own)

namespace LyN::MotionLibrary {

u32 collideMeshBox(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const MeshData& data = *mesh.data;
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const Aabb bounds = box.aabb(local.toTransform());
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inv.x, bounds.min.y * inv.y, bounds.min.z * inv.z},
                     {bounds.max.x * inv.x, bounds.max.y * inv.y, bounds.max.z * inv.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 t : triangles) {
        // 0x91D8E9: (3 × t) & 0xFFFF
        const u32 first = (u32(t) * 3u) & 0xFFFFu;
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(first + k)];
            return pair.frameA.apply({p.x * mesh.scale.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0}).xyz();
        };

        const u32 n = collideTriangleBox(box, pair.frameB, point(0), point(1), point(2), out + count, max - count,
                                         pair.patchFilter, pair.edgeAxes);
        for (u32 i = 0; i < n; i++) {
            Contact& c = out[count + i];
            std::swap(c.pointA, c.pointB);
            c.normal = {-c.normal.x, -c.normal.y, -c.normal.z};
            c.key = u32(t) << 16 | data.patch(t);
        }

        count += n;
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

u32 collideMeshCapsule(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const MeshData& data = *mesh.data;
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const f32 l = capsule.halfLength;
    CapsuleSegment seg;

    seg.p0 = local.apply({0, -l, 0, 0});
    seg.d = mulRows(local.rotation(), {0, l + l, 0, 0});
    seg.p1 = seg.d + seg.p0;
    const Aabb box = capsule.aabb(local.toTransform());
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{box.min.x * inv.x, box.min.y * inv.y, box.min.z * inv.z},
                     {box.max.x * inv.x, box.max.y * inv.y, box.max.z * inv.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 t : triangles) {
        if (max <= count) break;
        const auto& tri = data.triangles()[t];
        auto point = [&](u16 i) {
            const Vec3 p = data.points()[i];
            return V4{p.x * mesh.scale.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0};
        };

        const u32 key = u32(t) << 16 | data.patch(t);
        count += collideTriangleCapsule(seg, l, capsule.radius, point(tri[0]), point(tri[1]), point(tri[2]),
                                        pair.frameA, out + count, max - count, key);
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

u32 collideMeshHull(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // 0x923B10: the frames' w lanes masked
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const Frame local = compose(fb, inverse(fa));
    const Aabb bounds = hull.aabb(local.toTransform());
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inv.x, bounds.min.y * inv.y, bounds.min.z * inv.z},
                     {bounds.max.x * inv.x, bounds.max.y * inv.y, bounds.max.z * inv.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 t : triangles) {
        // 0x923F30: 3 × t in 32 bits
        const u32 first = u32(t) * 3u;
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(first + k)];
            return fa.apply(V4{p.x * mesh.scale.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0}).xyz();
        };

        const u32 n = collideTriangleHull(hull.polytope(), fb, point(0), point(1), point(2), out + count, max - count,
                                          pair.patchFilter, pair.edgeAxes);
        for (u32 i = 0; i < n; i++) {
            Contact& c = out[count + i];
            std::swap(c.pointA, c.pointB);
            c.normal = {-c.normal.x, -c.normal.y, -c.normal.z};
            c.key = u32(t) << 16 | data.patch(t);
        }

        count += n;
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

u32 collideMeshSphere(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The sphere in the mesh's frame and its box there (0x8EF400)
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const V4 centre = local.t;
    const Aabb box = sphere.aabb(local.toTransform());

    // The box in the mesh's unscaled frame (× 1/scale per axis)
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{inv.x * box.min.x, inv.y * box.min.y, inv.z * box.min.z},
                     {inv.x * box.max.x, inv.y * box.max.y, inv.z * box.max.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter (when the mesh has per-triangle materials) compares the
    // materials' groups and rules, all −1 (docs/formats/motion_library.md 8.1): it always passes
    u32 count = 0;
    for (u16 t : triangles) {
        if (max <= count) break;
        const auto& tri = data.triangles()[t];
        auto point = [&](u16 i) {
            const Vec3 p = data.points()[i];
            return V4{mesh.scale.x * p.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0};
        };

        const u32 key = u32(t) << 16 | data.patch(t);
        count += collideTriangleSphere(centre, sphere.radius, point(tri[0]), point(tri[1]), point(tri[2]), pair.frameA,
                                       key, out[count]);
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

void filterPatches(Contact* c, u32& count) {
    std::vector<u16> patches;
    for (u32 i = 0; i < count; i++) {
        bool seen = false;
        for (u16 p : patches) seen = seen || p == c[i].patch();
        if (!seen) patches.push_back(c[i].patch());
    }

    for (u16 patch : patches) {
        f32 best = 3.4028235e38f;
        Vec3 n{0, 0, 0};
        for (u32 i = 0; i < count; i++) {
            if (c[i].patch() == patch && c[i].separation < best) {
                n = c[i].normal;
                best = c[i].separation;
            }
        }

        for (u32 i = 0; i < count;) {
            const Contact& k = c[i];
            if (k.patch() == patch && (0.001f < std::fabs(k.normal.x - n.x) || 0.001f < std::fabs(k.normal.y - n.y) ||
                                       0.001f < std::fabs(k.normal.z - n.z))) {
                c[i] = c[count - 1];
                count--;
                continue;
            }

            i++;
        }
    }
}

}  // namespace LyN::MotionLibrary
