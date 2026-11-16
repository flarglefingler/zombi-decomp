#include "MotionLibrary/Collision/overlap_mesh_box.h"

#include <vector>

#include "MotionLibrary/Collision/overlap_triangle_box.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

namespace LyN::MotionLibrary {

bool overlapMeshBox(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91EEB6 to 0x91EF3E)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91EF53 to 0x91F055: the box in the mesh's frame, its box (the shape's vt+8) divided by the
    // mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const Aabb bounds = box.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The box's half extents (+0x18) with the w lane cleared
    const V4 half = V4::from(box.halfExtents).masked();
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91F224)

    for (u16 t : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (overlap_mesh_filter.h)
            const Material* material = mesh.materialOf(t);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91F268 to 0x91F51D: the triangle's three points (the index array +0x24 at 3t + k, no
        // 16-bit wrap), each scaled, through the mesh's frame, less the box's centre, then onto the
        // box's axes (the rows' dots summed (y + x) + z)
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(u32(t) * 3u + k)];
            const V4 scaled = V4{mesh.scale.x * p.x, mesh.scale.y * p.y, mesh.scale.z * p.z, 0};
            const V4 relative = frameA.apply(scaled) - frameB.t;

            return rowDots(frameB.rotation(), relative).xyz();
        };

        if (overlapTriangleBox(point(0), point(1), point(2), half.xyz())) return true;  // 0x8CD280
    }

    return false;
}

}  // namespace LyN::MotionLibrary
