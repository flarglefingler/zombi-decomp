#pragma once

#include <memory>
#include <vector>

#include "MotionLibrary/Shapes/mesh_data.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

// The triangle mesh (type 6, vtable 0xCB2ACC, 0x38 bytes; 0x881D10 -> 0x8F3620): the shared mesh
// data (+0x18), a material table and per-triangle material indices (+0x1C..+0x28), the scale
// (+0x2C, (1, 1, 1) by default: the engine scales the points itself). Not volumetric: it has no
// mass, and collides only on a static or keyframed body.
namespace LyN::MotionLibrary {

class ShapeMesh final : public Shape {
public:
    explicit ShapeMesh(std::shared_ptr<const MeshData> data) : Shape(kTriMesh), data(std::move(data)) {}
    Aabb aabb(const Transform& world) const override;  // 0x8F38B0

    // 0x8F3B30 -> 0x8881A0 (MotionLibrary/Queries/ray_mesh.cpp)
    bool castRay(const QueryRecord& q, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& q) const override;                 // 0x8F3B10 -> 0x8883A0

    std::shared_ptr<const MeshData> data;  // +0x18

    // +0x1C / +0x20: the materials its triangles pick, and +0x24 / +0x28 the pick of each kept
    // triangle (0x881E60 -> 0x8818B0, 0x881810); empty when it has none (the shape's own material)
    std::vector<const Material*> triangleMaterials;
    std::vector<u8> triangleMaterial;
    Vec3 scale{1, 1, 1};                   // +0x2C

    // The material of a kept triangle (the contacts' 0x90C6D0 / 0x90B4C0)
    const Material* materialOf(u32 triangle) const {
        if (triangleMaterial.empty()) return material;
        return triangleMaterials[triangleMaterial[triangle]];
    }
};

}  // namespace LyN::MotionLibrary
