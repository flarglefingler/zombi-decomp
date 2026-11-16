#include "MotionLibrary/Collision/box_polytope.h"

namespace LyN::MotionLibrary {

namespace {

constexpr u16 kBoxIndices[24] = {0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7, 2, 1, 0, 3, 7, 4, 5, 6};
constexpr PolytopeEdge kBoxEdges[12] = {{4, 0, 3, 0}, {5, 1, 0, 1}, {6, 2, 1, 2}, {7, 3, 2, 3},
                                        {4, 5, 0, 5}, {5, 6, 1, 5}, {6, 7, 2, 5}, {7, 4, 3, 5},
                                        {0, 1, 0, 4}, {1, 2, 1, 4}, {2, 3, 2, 4}, {3, 0, 3, 4}};

}  // namespace

BoxPolytope::BoxPolytope(Vec3 h)
    : points{{h.x, -h.y, h.z}, {h.x, -h.y, -h.z}, {-h.x, -h.y, -h.z}, {-h.x, -h.y, h.z},
             {h.x, h.y, h.z},  {h.x, h.y, -h.z},  {-h.x, h.y, -h.z},  {-h.x, h.y, h.z}},
      faces{{{1, 0, 0}, h.x, 4, 0},  {{0, 0, -1}, h.z, 4, 4},  {{-1, 0, 0}, h.x, 4, 8},
            {{0, 0, 1}, h.z, 4, 12}, {{0, -1, 0}, h.y, 4, 16}, {{0, 1, 0}, h.y, 4, 20}},
      polytope{points, faces, kBoxEdges, kBoxIndices, 8, 6, 12} {}

}  // namespace LyN::MotionLibrary
