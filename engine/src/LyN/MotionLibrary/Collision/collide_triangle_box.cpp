#include "MotionLibrary/Collision/collide_triangle_box.h"

#include <cmath>

#include "MotionLibrary/Collision/box_polytope.h"
#include "MotionLibrary/Collision/polytope_contacts.h"
#include "MotionLibrary/Collision/polytope_sat.h"

namespace LyN::MotionLibrary {

namespace {

// The triangle's faces' points (0xCB27B0) and edges (0xDB5914)
constexpr u16 kTriangleIndices[6] = {0, 1, 2, 2, 1, 0};
constexpr PolytopeEdge kTriangleEdges[3] = {{0, 1, 0, 1}, {1, 2, 0, 1}, {2, 0, 0, 1}};

}  // namespace

u32 collideTriangleBox(const ShapeBox& box, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                       bool reduce, bool edges) {
    // 0x8B8830: the box
    const BoxPolytope boxPoly(box.halfExtents);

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
    const SatResult axis = querySat(frame, boxPoly.polytope, identity, triPoly, edges);

    return polytopeContacts(out, max, frame, boxPoly.polytope, identity, triPoly, axis, reduce);
}

}  // namespace LyN::MotionLibrary
