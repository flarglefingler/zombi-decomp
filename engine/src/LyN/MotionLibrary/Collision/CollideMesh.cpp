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

// CollideMesh (source): the narrowphase routines of a triangle mesh (shape A) against a box, a capsule, a convex hull
// and a sphere (shape B): the other shape's box in the mesh's frame is queried in the mesh's tree, each triangle met is
// tested against the other shape (CollideTriangle.h) and its contacts get the key triangle << 16 | patch; then
// filterPatches, the internal-edge fix of the contacts that touch one coplanar patch.
// Was: collide_mesh_box.cpp, collide_mesh_capsule.cpp, collide_mesh_hull.cpp, collide_mesh_sphere.cpp,
// mesh_patch_filter.cpp.
// Specified in docs/formats/motion_library.md 8.1, 8.4.

namespace LyN::MotionLibrary {

namespace {

// 0x91D8E9: the box routine keeps 3 × triangle in 16 bits (MOVZX ECX, AX at 0x91D8EC; docs/known-bugs.md #98)
constexpr u32 kTriangleIndexMask = 0xFFFFu;

// The contact's key holds the triangle in its high 16 bits and the coplanar patch in its low 16
constexpr u32 kKeyTriangleShift = 16;

// A contact's normal differs from its patch's when a component differs by more than this (0.001)
constexpr f32 kPatchNormalTolerance = 0.001f;

}  // namespace

// The four routines below repeat the same steps (query, per-triangle test, patch filter) and stay as they are: the
// compiler inlines the triangle routines differently once the steps are shared.
u32 collideMeshBox(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const MeshData& data = *mesh.data;
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const Aabb bounds = box.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 triangle : triangles) {
        // 0x91D8E9: (3 × triangle) & 0xFFFF
        const u32 first = (u32(triangle) * 3u) & kTriangleIndexMask;
        auto point = [&](u32 corner) {
            const Vec3 position = data.points()[data.index(first + corner)];

            return pair.frameA
                .apply({position.x * mesh.scale.x, position.y * mesh.scale.y, position.z * mesh.scale.z, 0})
                .xyz();
        };

        const u32 triangleContacts = collideTriangleBox(box, pair.frameB, point(0), point(1), point(2), out + count,
                                                        max - count, pair.patchFilter, pair.edgeAxes);
        for (u32 i = 0; i < triangleContacts; i++) {
            Contact& contact = out[count + i];
            std::swap(contact.pointA, contact.pointB);
            contact.normal = {-contact.normal.x, -contact.normal.y, -contact.normal.z};
            contact.key = u32(triangle) << kKeyTriangleShift | data.patch(triangle);
        }

        count += triangleContacts;
    }

    if (pair.patchFilter) filterPatches(out, count);

    return count;
}

u32 collideMeshCapsule(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const MeshData& data = *mesh.data;
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const f32 halfLength = capsule.halfLength;
    CapsuleSegment segment;

    segment.p0 = local.apply({0, -halfLength, 0, 0});
    segment.d = mulRows(local.rotation(), {0, halfLength + halfLength, 0, 0});
    segment.p1 = segment.d + segment.p0;

    const Aabb box = capsule.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{box.min.x * inverseScale.x, box.min.y * inverseScale.y, box.min.z * inverseScale.z},
                     {box.max.x * inverseScale.x, box.max.y * inverseScale.y, box.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 triangle : triangles) {
        if (max <= count) break;

        const auto& cornerIndices = data.triangles()[triangle];
        auto point = [&](u16 pointIndex) {
            const Vec3 position = data.points()[pointIndex];

            return V4{position.x * mesh.scale.x, position.y * mesh.scale.y, position.z * mesh.scale.z, 0};
        };

        const u32 key = u32(triangle) << kKeyTriangleShift | data.patch(triangle);
        count += collideTriangleCapsule(segment, halfLength, capsule.radius, point(cornerIndices[0]),
                                        point(cornerIndices[1]), point(cornerIndices[2]), pair.frameA, out + count,
                                        max - count, key);
    }

    if (pair.patchFilter) filterPatches(out, count);

    return count;
}

u32 collideMeshHull(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // 0x923B10: the frames' w lanes masked
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const Frame local = compose(frameB, inverse(frameA));
    const Aabb bounds = hull.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 triangle : triangles) {
        // 0x923F30: 3 × triangle in 32 bits
        const u32 first = u32(triangle) * 3u;
        auto point = [&](u32 corner) {
            const Vec3 position = data.points()[data.index(first + corner)];

            return frameA.apply(V4{position.x * mesh.scale.x, position.y * mesh.scale.y, position.z * mesh.scale.z, 0})
                .xyz();
        };

        const u32 triangleContacts = collideTriangleHull(hull.polytope(), frameB, point(0), point(1), point(2),
                                                         out + count, max - count, pair.patchFilter, pair.edgeAxes);
        for (u32 i = 0; i < triangleContacts; i++) {
            Contact& contact = out[count + i];
            std::swap(contact.pointA, contact.pointB);
            contact.normal = {-contact.normal.x, -contact.normal.y, -contact.normal.z};
            contact.key = u32(triangle) << kKeyTriangleShift | data.patch(triangle);
        }

        count += triangleContacts;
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
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{inverseScale.x * box.min.x, inverseScale.y * box.min.y, inverseScale.z * box.min.z},
                     {inverseScale.x * box.max.x, inverseScale.y * box.max.y, inverseScale.z * box.max.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter (when the mesh has per-triangle materials) compares the
    // materials' groups and rules, all −1 (docs/formats/motion_library.md 8.1): it always passes
    u32 count = 0;
    for (u16 triangle : triangles) {
        if (max <= count) break;

        const auto& cornerIndices = data.triangles()[triangle];
        auto point = [&](u16 pointIndex) {
            const Vec3 position = data.points()[pointIndex];

            return V4{mesh.scale.x * position.x, position.y * mesh.scale.y, position.z * mesh.scale.z, 0};
        };

        const u32 key = u32(triangle) << kKeyTriangleShift | data.patch(triangle);
        count += collideTriangleSphere(centre, sphere.radius, point(cornerIndices[0]), point(cornerIndices[1]),
                                       point(cornerIndices[2]), pair.frameA, key, out[count]);
    }

    if (pair.patchFilter) filterPatches(out, count);

    return count;
}

void filterPatches(Contact* contacts, u32& count) {
    // The patches the contacts touch, in the order they first appear
    std::vector<u16> patches;
    for (u32 i = 0; i < count; i++) {
        bool seen = false;
        for (u16 patch : patches) seen = seen || patch == contacts[i].patch();
        if (!seen) patches.push_back(contacts[i].patch());
    }

    for (u16 patch : patches) {
        // The patch's normal: the deepest contact's (the least separation, the first of equals)
        f32 deepest = 3.4028235e38f;  // the largest float: any separation beats it
        Vec3 patchNormal{0, 0, 0};
        for (u32 i = 0; i < count; i++) {
            if (contacts[i].patch() == patch && contacts[i].separation < deepest) {
                patchNormal = contacts[i].normal;
                deepest = contacts[i].separation;
            }
        }

        // Every contact of the patch whose normal differs from it by more than 0.001 in a component is replaced by
        // the last contact (the count dropping by one) and the slot is checked again
        for (u32 i = 0; i < count;) {
            const Contact& contact = contacts[i];
            if (contact.patch() == patch && (kPatchNormalTolerance < std::fabs(contact.normal.x - patchNormal.x) ||
                                             kPatchNormalTolerance < std::fabs(contact.normal.y - patchNormal.y) ||
                                             kPatchNormalTolerance < std::fabs(contact.normal.z - patchNormal.z))) {
                contacts[i] = contacts[count - 1];
                count--;
                continue;
            }

            i++;
        }
    }
}

}  // namespace LyN::MotionLibrary
