#pragma once

#include <vector>

#include "Pilot/AstarWithFanning.h"
#include "Pilot/PathRequest.h"

// Pathfinder (header): Pilot's path service, one class.
//   Pathfinder  a synchronous path from a request: the A* over the navmeshes, then the corridor turned into points.
// Was: pathfinder.h (only renamed). The members are defined in Pathfinder.cpp and the corner-pulling in
// pathfinder_corners.cpp.
//
// Pilot::Pathfinder (0x80 bytes, constructor 0x413F30, vtable 0xD23DF0; the exe's singleton
// DAT_00DF8318): a synchronous path from a request. compute (vt+0, 0x4166F0) locates both ends on
// the navmeshes and runs the A* into the raw result, the corridor; extract (vt+0x14, 0x4142C0)
// turns the corridor into the path's points by pulling a string through its portals
// (pathfinder_corners.cpp).
namespace LyN::Pilot {

class NavMeshManager;
struct Triangle;

class Pathfinder {
public:
    explicit Pathfinder(const NavMeshManager& meshes) : meshes_(meshes), astar_(meshes) {}

    // vt+0 (0x4166F0) with the Pathfinder's own cost filter (+8): 0 a complete path, 1 none (a
    // partial path in `result` when the request allows one), 2 [the A* ran out of its open list
    // before it started: not reached], 3 the start isn't on a navmesh, 4 the destination isn't,
    // 7 out of nodes, 8 a path that couldn't be built. `result` holds the corridor.
    int compute(const PathRequest& request, PathResult* result);

    // vt+0x14 (0x4142C0): the points of the result's corridor and their length; false when a link
    // on it is unknown.
    bool extract(const PathResult& result, std::vector<PathPoint>* points, f32* length) const;

    const AStarWithFanning& astar() const { return astar_; }

private:
    // pathfinder_corners.cpp
    struct Portal;
    bool corners(const PathResult& result, f32* length, std::vector<PathPoint>* points) const;
    void linkExit(const PathResult& result, u32 i, std::vector<PathPoint>* points) const;  // 0x4165D0
    void funnel(const Vec4& startWorld, const Vec4& startLocal, const Vec4& end, const PathResult& result, u32 first,
                u32 last, u64 link, std::vector<PathPoint>* points) const;
    void portals(const PathResult& result, u32 first, u32 last, const Vec4& start, const Vec4& end,
                 const std::vector<PathPoint>& points, std::vector<Portal>* out) const;
    void linkFrames(const std::vector<Portal>& portals) const;                         // 0x418BB0
    void linkPoints(std::vector<Portal>* portals, std::vector<PathPoint>* points) const;  // 0x416040

    const NavMeshManager& meshes_;
    AStarWithFanning astar_;  // +4
    PathCostFilter filter_;   // +8
};

}  // namespace LyN::Pilot
