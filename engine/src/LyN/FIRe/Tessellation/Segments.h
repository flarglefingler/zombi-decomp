#pragma once

#include <vector>

#include "FIRe/Tessellation/Edge.h"

namespace LyN::FIRe::Tessellation {

// What 0xB4E410 lays a fill's paths out as: per path the start point, then per node the control
// point and the end point (the control point equal to the end for a straight edge), in the
// shape's units (twips)
struct PathNode {
    i32 cx = 0, cy = 0, ex = 0, ey = 0;
};

struct Path {
    i32 x0 = 0, y0 = 0;
    std::vector<PathNode> nodes;
};

// One style's record in the exe's fill array (0xC bytes): its paths and its flag byte
struct FillPaths {
    std::vector<Path> paths;
    u8 flags = 0;  // +10: bit 0 a stroke, 2 has a texture, 4 curves, 8 lines, 0x20 shares an edge, 0x80 winding
};

// 0xB51F00: a fill's paths at the mesh's scale (a 16.16 factor), cut into the y-monotone curves
// the sweep takes; the list is returned oldest first (0xB51E90). `level` 2 is the exe's winding rule.
EdgeNode* buildEdges(Arena& arena, u32 scale, const FillPaths& fill);

// 0xB51F00 for a path already scaled and in segments, as the stroker feeds the same routine
class SegmentSink {
public:
    SegmentSink(Arena& arena, u8 level) : arena_(arena), level_(level) {}

    // 0xADD5D0
    void add(const Segment& s);

    // the list the segments made, oldest first (0xB51E90)
    EdgeNode* finish();

private:
    Arena& arena_;
    u8 level_;
    int depth_ = 0;
    EdgeNode* head_ = nullptr;
};

}  // namespace LyN::FIRe::Tessellation
