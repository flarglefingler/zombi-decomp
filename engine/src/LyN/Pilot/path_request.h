#pragma once

#include <vector>

#include "Pilot/nav_index.h"

// What Pilot's Pathfinder is asked and what it answers: the request (0xE0 bytes, constructor
// 0x4011D0), the raw result (0x70 bytes, 0xBC52E0: the triangle corridor the A* found) and the
// points the corridor becomes (0x30 bytes each).
namespace LyN::Pilot {

struct PathRequest {
    PathEndpoint start;        // +0
    PathEndpoint dest;         // +0x50
    bool partial = true;       // +0xA0: with no path, one to the reached triangle nearest the goal
    bool startAnyArea = true;  // +0xA1: the start is located whatever its triangle's area and mask
    std::vector<u32> avoid;    // +0xA4 (count +0xA8, data +0xAC): triangles not to start, end or pass
                               // in ("Triangle to Avoid")
};

// One step of the corridor (0x18 bytes): a triangle, or a navlink crossed from the triangle before.
struct CorridorEntry {
    u32 tri = kNoTriangle;  // +0
    u64 link = ~u64(0);     // +8
    u32 isLink = 0;         // +0x10
};

struct PathResult {
    std::vector<CorridorEntry> corridor;  // +0 capacity, +4 count, +8 data
    Vec4 startPos;                        // +0x10: the located start (the mesh's frame)
    Vec4 endPos;                          // +0x20: the located end (a partial path's: its last
                                          // triangle's centre, 0x4198F0)
    Vec4 startWorld;                      // +0x30
    Vec4 endWorld;                        // +0x40
    u32 startTri = kNoTriangle;           // +0x50
    u32 endTri = kNoTriangle;             // +0x54
    f32 cost = 0;                         // +0x5C: the goal node's f
};

// A point of the path (0x30 bytes).
struct PathPoint {
    Vec4 pos;                // +0
    u32 tri = kNoTriangle;   // +0x10: the triangle it's in (a corner: the corridor's beyond it)
    u64 link = ~u64(0);      // +0x18: the navlink it starts, −1 none
    u32 unknown20 = 0;       // +0x20
    i32 actorId = -1;        // +0x24: a moving mesh's actor
    i32 kind = 1;            // +0x28: its mesh's kind
};

}  // namespace LyN::Pilot
