#pragma once

#include <deque>

#include "FIRe/Tessellation/Edge.h"

// Sweep (header): what the tessellator's sweep makes of a fill's edges. `Band` is a stretch of rows between two
// edges, `Region` a piece of the fill made of bands, `RegionList` all of one fill's regions; `sweep` makes them
// (docs/formats/fire.md 8.7, item 4; implemented in Sweep.cpp).
namespace LyN::FIRe::Tessellation {

// A stretch of rows over which a region is bounded by the same two edges (or by the edges that
// continue them): 0x10 bytes in the exe, [0] the y it ends at (16.16)
struct Band {
    i32 yEnd = 0;
    EdgeNode* left = nullptr;
    EdgeNode* right = nullptr;
    Band* next = nullptr;  // [3]
};

// A piece of the fill between two chains of edges: its first row (16.16) and its bands, oldest
// first once the sweep is done
struct Region {
    i32 yStart = 0;
    Band* bands = nullptr;
    Region* next = nullptr;
};

// What one fill's sweep made
struct RegionList {
    Region* head = nullptr;
    std::deque<Region> regions;
    std::deque<Band> bands;
};

// 0xB3F210: sweeps a fill's edges (oldest first, from SegmentSink::finish) row by row over integer
// rows, cutting the fill into regions between the edges the fill rule pairs. `arena` keeps the
// edge walkers; `tolerance` is the device byte +0x12E << 14 (0x10000 with the byte 4).
bool sweep(Arena& arena, EdgeNode* edges, i32 tolerance, RegionList& out);

}  // namespace LyN::FIRe::Tessellation
