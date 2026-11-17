#pragma once

#include <vector>

#include "Pilot/Geometry.h"
#include "Pilot/NavLinks.h"

// PathRequest (header): the plain types of one path search, shared by the Pathfinder and its A*.
//   PathCostFilter  the A*'s cost and estimate (the straight distance) and its goal test.
//   PathRequest     what is asked: the two endpoints, whether a partial path will do, the triangles to avoid.
//   CorridorEntry   one step of the raw answer: a triangle, or a navlink crossed; PathResult holds the corridor.
//   PathResult      the raw answer of the A*: the corridor, the located ends and the cost.
//   PathPoint       one point of the path the corridor is turned into.
// Was: path_cost_filter.h (PathCostFilter), path_request.h (PathRequest, CorridorEntry, PathResult, PathPoint).

namespace LyN::Pilot {

constexpr u64 kNoPathLink = ~u64(0);  // a corridor step or a path point that crosses no navlink (-1)

// The A*'s cost filter: the Pathfinder's own (+8, vtable 0xD23E1C; constructed in 0x413F30), which
// every path the gamecode asks for uses (Navigation/Path.h: the requests never ask for the cost
// filter LyN's path object can build, 0xBD3620, docs/known-bugs.md #44). It holds the goal's
// triangle; its cost between two points and its estimate from a point to the goal are both the
// straight distance.
class PathCostFilter {
public:
    void setGoal(u32 tri) { goal_ = tri; }               // vt+4 (0x413C80)
    bool isGoal(u32 tri) const { return tri == goal_; }  // vt+8 (0x413C90)

    // vt+0xC / vt+0x14 (0x413CD0): |b − a| (the triangles they're in aren't read)
    f32 cost(const Vec4& a, const Vec4& b) const { return length(b - a); }
    f32 estimate(const Vec4& from, const Vec4& goal) const { return length(goal - from); }

private:
    u32 goal_ = kNoTriangle;  // +4: no goal yet (-1)
};

// What Pilot's Pathfinder is asked and what it answers: the request (0xE0 bytes, constructor
// 0x4011D0), the raw result (0x70 bytes, 0xBC52E0: the triangle corridor the A* found) and the
// points the corridor becomes (0x30 bytes each).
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
    u64 link = kNoPathLink;  // +8
    u32 isLink = 0;         // +0x10
};

// The raw result of the A*: the corridor and the located ends (0x70 bytes, 0xBC52E0).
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
    u64 link = kNoPathLink;  // +0x18: the navlink it starts, −1 none
    u32 unknown20 = 0;       // +0x20
    i32 actorId = -1;        // +0x24: a moving mesh's actor
    i32 kind = 1;            // +0x28: its mesh's kind
};

}  // namespace LyN::Pilot
