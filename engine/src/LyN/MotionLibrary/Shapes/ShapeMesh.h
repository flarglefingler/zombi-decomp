#pragma once

#include <memory>
#include <vector>
#include <array>
#include <optional>

#include "MotionLibrary/Shapes/Shapes.h"
#include "Gear/Types.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/MeshTree.h"

// ShapeMesh (header): the triangle mesh shape and the data it shares.
//   MeshData    a mesh's points and triangles (the degenerate ones dropped), each triangle's coplanar patch and the
//               quantised AABB tree (MeshTree.h), shared by every mesh shape made from one .geo
//   ShapeMesh   the library shape of type 6 (not volumetric: no mass, collides only on a static or keyframed body)
// Was: shape_mesh.h (ShapeMesh), mesh_data.h (MeshData).
// Specified in docs/formats/motion_library.md 8.1.

namespace LyN::MotionLibrary {

// A triangle mesh's shared data (0x887860, 0x78 bytes; docs/formats/motion_library.md 8.1): its
// points (+0x18, a u16 count), its triangles (+0x24, three u16 each) without the degenerate ones
// (0x887C50), the map back to the original triangle indices that hits report (+0x34, only when a
// triangle was dropped), the coplanar patch of each triangle (+0x3C, 0x889A10) and the quantised
// AABB tree (0x889880, MeshTree.h, was mesh_tree.h). Shared by every mesh shape made from one .geo.
class MeshData {
public:
    // The .geo's points and its triangles (three point indices each, across the elements in
    // order: 0x4CC020); the engine always asks for the degenerate triangles to be dropped
    MeshData(std::vector<Vec3> points, const std::vector<u16>& indices);

    const std::vector<Vec3>& points() const { return points_; }

    // The kept triangles
    const std::vector<std::array<u16, 3>>& triangles() const { return triangles_; }

    // The kept triangles' point indices as the one array they are (+0x24): entry i
    u16 index(u32 i) const { return triangles_[i / 3][i % 3]; }

    // A kept triangle's index among the .geo's triangles
    u32 originalIndex(u32 triangle) const { return original_.empty() ? triangle : original_[triangle]; }

    // A kept triangle's coplanar patch (2 and up)
    u16 patch(u32 triangle) const { return patches_[triangle]; }

    // +0x50 / +0x44: the tree's origin and size, the kept triangles' boxes' box (its size grown by
    // 1.000001, 0x886A30); a mesh of fewer than two triangles has no tree (the exe's build reads
    // past its arrays there), and [I] keeps the points' box
    Vec3 boundsMin() const { return min_; }
    Vec3 boundsSize() const { return size_; }

    // +0x44 .. : the quantised AABB tree (MeshTree.h, was mesh_tree.h), none for a mesh of fewer than two triangles
    const MeshTree* tree() const { return tree_ ? &*tree_ : nullptr; }

    // The tree's box query (0x886F40 -> 0x8844D0): the kept triangles the tree's boxes meet `box`
    // with (in the mesh's own, unscaled frame), in the tree's walk's order, all of them (the callers
    // ask for 0x80 first and then for the lot when the first reaches 0x80, which gives the same list).
    // [I] A mesh without a tree gives the triangles whose box meets `box`, in index order
    void query(const Aabb& box, std::vector<u16>& out) const;

private:
    void dropDegenerates();  // 0x887C50
    void buildPatches();     // 0x889A10 with 0x88A070

    std::vector<Vec3> points_;
    std::vector<std::array<u16, 3>> triangles_;
    std::vector<u16> original_;
    std::vector<u16> patches_;
    Vec3 min_, size_;
    std::optional<MeshTree> tree_;
};

// The triangle mesh (type 6, vtable 0xCB2ACC, 0x38 bytes; 0x881D10 -> 0x8F3620): the shared mesh
// data (+0x18), a material table and per-triangle material indices (+0x1C..+0x28), the scale
// (+0x2C, (1, 1, 1) by default: the engine scales the points itself). Not volumetric: it has no
// mass, and collides only on a static or keyframed body.
class ShapeMesh final : public Shape {
public:
    explicit ShapeMesh(std::shared_ptr<const MeshData> data) : Shape(kTriMesh), data(std::move(data)) {}
    Aabb aabb(const Transform& world) const override;  // 0x8F38B0

    // 0x8F3B30 -> 0x8881A0 (MotionLibrary/Queries/Rays.cpp)
    bool castRay(const QueryRecord& record, ShapeHits& hits) const override;
    bool anyRayHit(const QueryRecord& record) const override;  // 0x8F3B10 -> 0x8883A0

    std::shared_ptr<const MeshData> data;  // +0x18

    // +0x1C / +0x20: the materials its triangles pick, and +0x24 / +0x28 the pick of each kept
    // triangle (0x881E60 -> 0x8818B0, 0x881810); empty when it has none (the shape's own material)
    std::vector<const Material*> triangleMaterials;
    std::vector<u8> triangleMaterial;
    Vec3 scale{1, 1, 1};  // +0x2C

    // The material of a kept triangle (the contacts' 0x90C6D0 / 0x90B4C0)
    const Material* materialOf(u32 triangle) const {
        if (triangleMaterial.empty()) return material;
        return triangleMaterials[triangleMaterial[triangle]];
    }
};

}  // namespace LyN::MotionLibrary
