#pragma once

#include <array>
#include <vector>

#include "core/types.h"
#include "mot/math.h"

// A triangle mesh's shared data (0x887860, 0x78 bytes; docs/formats/motion_library.md 8.1): its
// points (+0x18, a u16 count), its triangles (+0x24, three u16 each), the map back to the
// original triangle indices that hits report (+0x3C), the coplanar patches (0x889A10) and the
// quantised AABB tree (0x889880). Shared by every mesh shape made from one .geo.
namespace mot {

class MeshData {
public:
    // The .geo's points and its triangles (three point indices each, across the elements in
    // order: 0x4CC020)
    MeshData(std::vector<Vec3> points, const std::vector<u16>& indices);

    const std::vector<Vec3>& points() const { return points_; }
    const std::vector<std::array<u16, 3>>& triangles() const { return triangles_; }
    // +0x50: the points' minimum; +0x44: the box's size (maximum − minimum)
    Vec3 boundsMin() const { return min_; }
    Vec3 boundsSize() const { return size_; }

private:
    std::vector<Vec3> points_;
    std::vector<std::array<u16, 3>> triangles_;
    Vec3 min_, size_;
};

}  // namespace mot
