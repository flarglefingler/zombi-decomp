#include "mot/collision/collide_triangle_box.h"

#include <cmath>

#include "mot/collision/polytope.h"
#include "mot/collision/polytope_contacts.h"
#include "mot/collision/polytope_sat.h"

namespace mot {

namespace {

// The box's faces' points (0xCB27BC) and edges (0xDB5930, filled at the first call)
constexpr u16 kBoxIndices[24] = {0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7, 2, 1, 0, 3, 7, 4, 5, 6};
constexpr PolytopeEdge kBoxEdges[12] = {{4, 0, 3, 0}, {5, 1, 0, 1}, {6, 2, 1, 2}, {7, 3, 2, 3}, {4, 5, 0, 5}, {5, 6, 1, 5},
                                        {6, 7, 2, 5}, {7, 4, 3, 5}, {0, 1, 0, 4}, {1, 2, 1, 4}, {2, 3, 2, 4}, {3, 0, 3, 4}};
// The triangle's (0xCB27B0, 0xDB5914)
constexpr u16 kTriangleIndices[6] = {0, 1, 2, 2, 1, 0};
constexpr PolytopeEdge kTriangleEdges[3] = {{0, 1, 0, 1}, {1, 2, 0, 1}, {2, 0, 0, 1}};

}  // namespace

u32 collideTriangleBox(const ShapeBox& box, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                       bool reduce, bool edges) {
    // 0x8B8830: the box
    const f32 hx = box.halfExtents.x, hy = box.halfExtents.y, hz = box.halfExtents.z;
    const Vec3 boxPoints[8] = {{hx, -hy, hz},  {hx, -hy, -hz}, {-hx, -hy, -hz}, {-hx, -hy, hz},
                               {hx, hy, hz},   {hx, hy, -hz},  {-hx, hy, -hz},  {-hx, hy, hz}};
    const PolytopeFace boxFaces[6] = {{{1, 0, 0}, hx, 4, 0},   {{0, 0, -1}, hz, 4, 4}, {{-1, 0, 0}, hx, 4, 8},
                                      {{0, 0, 1}, hz, 4, 12},  {{0, -1, 0}, hy, 4, 16}, {{0, 1, 0}, hy, 4, 20}};
    Polytope boxPoly{boxPoints, boxFaces, kBoxEdges, kBoxIndices, 8, 6, 12};
    // The triangle: its normal (b − a) × (c − a) normalised, its two faces
    Vec3 n{(c.z - a.z) * (b.y - a.y) - (c.y - a.y) * (b.z - a.z), (c.x - a.x) * (b.z - a.z) - (c.z - a.z) * (b.x - a.x),
           (c.y - a.y) * (b.x - a.x) - (c.x - a.x) * (b.y - a.y)};
    const f32 k = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);
    n = {n.x * k, n.y * k, n.z * k};
    const Vec3 m{-n.x, -n.y, -n.z};
    const Vec3 triPoints[3] = {a, b, c};
    const PolytopeFace triFaces[2] = {{n, (n.y * a.y + n.x * a.x) + n.z * a.z, 3, 0},
                                      {m, (m.y * a.y + m.x * a.x) + m.z * a.z, 3, 3}};
    Polytope triPoly{triPoints, triFaces, kTriangleEdges, kTriangleIndices, 3, 2, 3};
    const Frame identity;
    const SatResult axis = querySat(frame, boxPoly, identity, triPoly, edges);
    return polytopeContacts(out, max, frame, boxPoly, identity, triPoly, axis, reduce);
}

}  // namespace mot
