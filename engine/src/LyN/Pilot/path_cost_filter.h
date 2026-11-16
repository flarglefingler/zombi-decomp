#pragma once

#include "Pilot/Vec4.h"

// The A*'s cost filter: the Pathfinder's own (+8, vtable 0xD23E1C; constructed in 0x413F30), which
// every path the gamecode asks for uses (Navigation/Path.h: the requests never ask for the cost
// filter LyN's path object can build, 0xBD3620, docs/known-bugs.md #44). It holds the goal's
// triangle; its cost between two points and its estimate from a point to the goal are both the
// straight distance.
namespace LyN::Pilot {

class PathCostFilter {
public:
    void setGoal(u32 tri) { goal_ = tri; }               // vt+4 (0x413C80)
    bool isGoal(u32 tri) const { return tri == goal_; }  // vt+8 (0x413C90)

    // vt+0xC / vt+0x14 (0x413CD0): |b − a| (the triangles they're in aren't read)
    f32 cost(const Vec4& a, const Vec4& b) const { return length(b - a); }
    f32 estimate(const Vec4& from, const Vec4& goal) const { return length(goal - from); }

private:
    u32 goal_ = 0xFFFFFFFF;  // +4
};

}  // namespace LyN::Pilot
