#pragma once

#include "mot/collision/polytope.h"

// The box as a convex polytope (docs/formats/motion_library.md 8.4), as the routines that need one
// build it on the stack (0x8B8830 box–triangle, 0x92A530 box–capsule): its eight points from the
// half extents, its six faces (+x, −z, −x, +z, −y, +y, each with its four points from 0xCB27BC)
// and its twelve edges (0xDB5930, filled at the routines' first call).
namespace mot {

inline constexpr u16 kBoxIndices[24] = {0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7, 2, 1, 0, 3, 7, 4, 5, 6};
inline constexpr PolytopeEdge kBoxEdges[12] = {{4, 0, 3, 0}, {5, 1, 0, 1}, {6, 2, 1, 2}, {7, 3, 2, 3},
                                               {4, 5, 0, 5}, {5, 6, 1, 5}, {6, 7, 2, 5}, {7, 4, 3, 5},
                                               {0, 1, 0, 4}, {1, 2, 1, 4}, {2, 3, 2, 4}, {3, 0, 3, 4}};

struct BoxPolytope {
    Vec3 points[8];
    PolytopeFace faces[6];
    Polytope polytope;

    explicit BoxPolytope(Vec3 he)
        : points{{he.x, -he.y, he.z}, {he.x, -he.y, -he.z}, {-he.x, -he.y, -he.z}, {-he.x, -he.y, he.z},
                 {he.x, he.y, he.z},  {he.x, he.y, -he.z},  {-he.x, he.y, -he.z},  {-he.x, he.y, he.z}},
          faces{{{1, 0, 0}, he.x, 4, 0},  {{0, 0, -1}, he.z, 4, 4},  {{-1, 0, 0}, he.x, 4, 8},
                {{0, 0, 1}, he.z, 4, 12}, {{0, -1, 0}, he.y, 4, 16}, {{0, 1, 0}, he.y, 4, 20}},
          polytope{points, faces, kBoxEdges, kBoxIndices, 8, 6, 12} {}
    BoxPolytope(const BoxPolytope&) = delete;
    BoxPolytope& operator=(const BoxPolytope&) = delete;
};

}  // namespace mot
