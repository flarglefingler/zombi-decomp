#pragma once

#include <array>
#include <vector>

#include "core/types.h"
#include "mot/math.h"

// A triangle mesh's shared data (0x887860, 0x78 bytes; docs/formats/motion_library.md 8.1): its
// points (+0x18, a u16 count), its triangles (+0x24, three u16 each) without the degenerate ones
// (0x887C50), the map back to the original triangle indices that hits report (+0x34, only when a
// triangle was dropped), the coplanar patch of each triangle (+0x3C, 0x889A10) and the quantised
// AABB tree (0x889880). Shared by every mesh shape made from one .geo.
namespace mot {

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
    // +0x50: the points' minimum; +0x44: the box's size (maximum − minimum)
    Vec3 boundsMin() const { return min_; }
    Vec3 boundsSize() const { return size_; }

    // The tree's box query (0x886F40 -> 0x8844D0): the kept triangles whose box meets `box` (in the
    // mesh's own, unscaled frame). [I] The tree isn't built (docs/deviations.md): every triangle is
    // tested, in index order, a box meeting the other's faces included; the original returns the
    // same triangles in its tree's order
    void query(const Aabb& box, std::vector<u16>& out) const;

private:
    void dropDegenerates();  // 0x887C50
    void buildPatches();     // 0x889A10 with 0x88A070

    std::vector<Vec3> points_;
    std::vector<std::array<u16, 3>> triangles_;
    std::vector<u16> original_;
    std::vector<u16> patches_;
    Vec3 min_, size_;
};

}  // namespace mot
