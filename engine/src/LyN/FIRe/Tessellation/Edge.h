#pragma once

#include <deque>
#include <vector>

#include "Gear/Types.h"

// The objects FIRe's tessellator sweeps (docs/formats/fire.md 8.7): the edges a path becomes at the
// mesh's scale, and what walks along them. EdgeNode is one y-monotone curve; Segment the form a
// curve arrives in; EdgeRec the walker that steps along an edge's curve by its forward differences
// in 16.16; ActiveEdge the sweep's record of an edge that crosses the current row; Arena the storage
// of one sweep, where the addresses of these stay put.
namespace LyN::FIRe::Tessellation {

struct EdgeRec;

// One curve (a straight edge has its control point on its end), y-monotone, with y0 < y1, in
// integer units of the mesh's scale. Layout of the exe's 0x2C-byte record: the list link +0, the
// sweep's link +4, the walker +8, the curve +0x10..+0x24, +0x28 straight, +0x29 the fill rule,
// +0x2A the direction.
struct EdgeNode {
    // The fill rules (the byte +0x29): 1 is even-odd, 2 the exe's winding rule
    static constexpr u8 kLevelEvenOdd = 1;
    static constexpr u8 kLevelWinding = 2;

    EdgeNode* next = nullptr;   // +0x00 the list b51f00 builds, newest first
    EdgeNode* order = nullptr;  // +0x04 b51e90 links them oldest first
    EdgeRec* rec = nullptr;     // +0x08
    i32 x0 = 0;                 // +0x10
    i32 y0 = 0;                 // +0x14
    i32 cx = 0;                 // +0x18
    i32 cy = 0;                 // +0x1C
    i32 x1 = 0;                 // +0x20
    i32 y1 = 0;                 // +0x24
    bool straight = false;      // +0x28 the curve is flat enough to be a line (0xB407A0)
    u8 level = 1;               // +0x29 1 even-odd, 2 winding (kLevelEvenOdd, kLevelWinding)
    i8 direction = 1;           // +0x2A +1, or -1 where the curve's ends were swapped
};

// One curve in the 28-byte form 0xADD5D0 takes: x0 y0 cx cy x1 y1 and the straight flag
struct Segment {
    i32 x0 = 0;
    i32 y0 = 0;
    i32 cx = 0;
    i32 cy = 0;
    i32 x1 = 0;
    i32 y1 = 0;
    bool straight = false;
};

// The walker along an edge, 0x3C bytes (0xB3FDF0): the curve's forward differences in 16.16 and
// where it stands (0xB40120, 0xB3FF70)
struct EdgeRec {
    EdgeNode* node = nullptr;        // [0]
    EdgeNode* bucketNext = nullptr;  // [1] the next edge starting in the same row
    i32 minX = 0;                    // [2]
    i32 maxX = 0;                    // [3]
    i32 x = 0;                       // [4] the position
    i32 y = 0;                       // [5]
    i32 dx = 0;                      // [6] the step
    i32 dy = 0;                      // [7]
    i32 dx0 = 0;                     // [8] the first step
    i32 dy0 = 0;                     // [9]
    i32 ddx = 0;                     // [10] the second differences
    i32 ddy = 0;                     // [11]
    i32 index = 0;                   // [12] steps taken
    i32 count = 0;                   // [13] steps in all, 2^shift
    i16 shift = 0;                   // [14]
    bool done = false;               // +0x3A

    // 0xB3FDF0
    void init(EdgeNode* edgeNode, i32 tolerance);

    // 0xB40120: the position at row rowStart (16.16): where the walker stands, and the x to add to
    // reach rowStart
    bool at(i32 rowStart, i32 rowEnd, i32& outX, i32& outY, i32& frac);

    // 0xB3FF70: the next point at or before rowLimit and the step to it
    bool next(i32 rowLimit, i32& outX, i32& outY, i32& stepX, i32& stepY);
};

// The sweep's record of an edge in the active list, 0x38 bytes (0xB40300)
struct ActiveEdge {
    // The kinds of edge (the byte +0x36)
    static constexpr u8 kTypeVertical = 0;
    static constexpr u8 kTypeLine = 1;
    static constexpr u8 kTypeCurve = 2;

    ActiveEdge* next = nullptr;  // +0
    ActiveEdge* prev = nullptr;  // +4
    i32 f8 = 0;                  // the slope; or a curve's first difference in x
    i32 fC = 0;                  // a curve's first difference in y
    i32 f10 = 0;                 // a curve's second difference in x
    i32 f14 = 0;                 // a curve's second difference in y
    i32 x = 0;                 // +0x18 the x at the row (16.16)
    i32 y = 0;                 // +0x1C a curve's y
    i32 steps = 0;             // +0x20 a curve's steps left
    i32 xPrev = 0;             // +0x24 the x at the row before
    EdgeNode* node = nullptr;  // +0x28
    i32 xInt = 0;              // +0x2C the integer x at the edge's start
    i32 yEnd = 0;              // +0x30 the row it ends at
    u8 type = 0;               // +0x36 0 vertical, 1 line, 2 curve (kTypeVertical, kTypeLine, kTypeCurve)

    // 0xB40300: the edge as it stands at `row`
    void start(const EdgeNode& edge, i32 row);

    // 0xB40480: a curve walked until its y reaches `rowRaw`
    void advanceTo(i32 rowRaw);
};

// The nodes and records of one sweep, kept where their addresses stay
struct Arena {
    std::deque<EdgeNode> nodes;
    std::deque<EdgeRec> recs;
    std::deque<ActiveEdge> actives;
};

}  // namespace LyN::FIRe::Tessellation
