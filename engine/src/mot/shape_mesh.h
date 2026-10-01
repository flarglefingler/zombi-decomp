#pragma once

#include <memory>

#include "mot/mesh_data.h"
#include "mot/shape.h"

// The triangle mesh (type 6, vtable 0xCB2ACC, 0x38 bytes; 0x881D10 -> 0x8F3620): the shared mesh
// data (+0x18), a material table and per-triangle material indices (+0x1C..+0x28), the scale
// (+0x2C, (1, 1, 1) by default: the engine scales the points itself). Not volumetric: it has no
// mass, and collides only on a static or keyframed body.
namespace mot {

class ShapeMesh final : public Shape {
public:
    explicit ShapeMesh(std::shared_ptr<const MeshData> data) : Shape(TriMesh), data(std::move(data)) {}
    Aabb aabb(const Transform& world) const override;  // 0x8F38B0

    std::shared_ptr<const MeshData> data;  // +0x18
    Vec3 scale{1, 1, 1};                   // +0x2C
};

}  // namespace mot
