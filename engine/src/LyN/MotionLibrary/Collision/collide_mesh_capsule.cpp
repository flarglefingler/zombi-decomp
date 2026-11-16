#include "MotionLibrary/Collision/collide_mesh_capsule.h"

#include <vector>

#include "MotionLibrary/Collision/collide_triangle_capsule.h"
#include "MotionLibrary/Collision/mesh_patch_filter.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
