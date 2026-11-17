#pragma once

#include <array>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// A triangle mesh's quantised AABB tree (0x889880 -> 0x886A30 -> the build 0x884FB0; the box walk
// 0x886F40 -> 0x8844D0; docs/formats/motion_library.md 8.1.1). A bounded k-d tree over the kept
// triangles: each node splits its triangles in two by sorting them along the axis whose split gives
// the smaller larger-child volume (a split near the middle of the sorted list, the cost the larger
// volume of the two halves' boxes), and stores both children's boxes in 12 bytes, as the parent's box
// (minimum and size) in 1/255 steps: per axis the lower bound of the child that starts higher and the
// upper bound of the child that ends lower, with the flag bits that say which child.
//
//   byte 0..2   x, y, z: the quantised lower bound (min = parent min + b/255 * size, pulled back by
//               1/510 before it is truncated, so the bound only grows the child's box)
//   byte 3      flags: bit 0 the first child is a triangle, bit 1 the second; bits 2, 3, 4 (x, y, z): the
//               first child is the one that starts higher on that axis; bits 5, 6, 7: the first child is
//               the one that ends lower
//   byte 4..6   x, y, z: the quantised upper bound (max = parent min + (255 - b)/255 * size, pushed
//               out by 1/510)
//   byte 7      unused
//   byte 8..9   the first child: a triangle's index among the kept ones, or a node's index
//   byte 10..11 the second child
//
// Nodes are numbered as the build makes them (the root 0, a node's two children in order, the
// triangles' leaves taking no number); a triangle is a leaf when its node holds two or less of them.
namespace LyN::MotionLibrary {

struct MeshTreeNode {
    u8 low[3];
    u8 flags;
    u8 high[3];
    u8 unused;
    u16 child[2];
};

class MeshTree {
public:
    // The kept triangles' point indices (3 each) over the points (a mesh of fewer than two triangles
    // has no tree: the exe's build reads past its arrays there, and no shipped mesh has fewer)
    MeshTree(const std::vector<Vec3>& points, const std::vector<std::array<u16, 3>>& triangles);

    // 0x886F40: the triangles whose boxes the tree's nodes put inside `box` (the mesh's own frame),
    // at most `maxCount` of them, in the walk's order
    u32 query(const Aabb& box, u32 maxCount, u16* outTriangles) const;

    // 0x886F60: the triangles a segment from `origin` along `direction` x `length`, grown by `extents`
    // (the half extents of what it carries), may meet in the mesh shape's scaled frame (`scale`, the
    // shape's +0x2C), at most `maxCount`, in the walk's order: the segment's separating-axis test
    // against each child's box (0x883BA0), or, for a direction along an axis (two of its components
    // at most 1e-4), the segment's box grown by the extents (0x8844D0)
    u32 querySegment(Vec3 origin, Vec3 direction, f32 length, Vec3 extents, Vec3 scale, u32 maxCount,
                     u16* outTriangles) const;

    Vec3 size() const { return size_; }     // +0x44: the points' box's size (x1.000001)
    Vec3 origin() const { return origin_; }  // +0x50: its minimum
    const std::vector<MeshTreeNode>& nodes() const { return nodes_; }  // +0x5C, a count of triangles less one

private:
    Vec3 size_, origin_;
    std::vector<MeshTreeNode> nodes_;
};

}  // namespace LyN::MotionLibrary
