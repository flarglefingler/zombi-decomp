#pragma once

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// Polytope (header): PolytopeFace, PolytopeEdge, Polytope, FaceQuery, EdgeQuery, SatResult, ClipPoint, ClipPlane, BoxPolytope.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   polytope.h                         PolytopeFace, PolytopeEdge, Polytope
//   polytope_sat.h                     FaceQuery, EdgeQuery, SatResult
//   polygon_clip.h                     ClipPoint, ClipPlane
//   box_polytope.h                     BoxPolytope

namespace LyN::MotionLibrary {

// A convex polytope as the library's convex routines take it (docs/formats/motion_library.md
// 8.4): the box and the triangle are built on the stack by their routines (0x8B8830), a hull keeps
// its own. +0 its points (12 bytes each, in its frame), +4 its faces (0x14 bytes: the plane's
// normal and offset, n·p = offset on the face, then a u16 point count and the u16 index of its
// first point in +0xC), +8 its edges (8 bytes: its two points' indices, then its two faces'), +0xC
// the faces' points in order, +0x10 / +0x12 / +0x14 the u16 counts of points, faces and edges.
struct PolytopeFace {
    Vec3 normal;
    f32 offset = 0;
    u16 count = 0, first = 0;
};

struct PolytopeEdge {
    u16 v0 = 0, v1 = 0;  // its points
    u16 f0 = 0, f1 = 0;  // the faces it joins
};

struct Polytope {
    const Vec3* points = nullptr;
    const PolytopeFace* faces = nullptr;
    const PolytopeEdge* edges = nullptr;
    const u16* indices = nullptr;
    u16 pointCount = 0, faceCount = 0, edgeCount = 0;
};

// The separating-axis test of two convex polytopes in their frames (docs/formats/motion_library.md
// 8.4): A's faces, B's faces, then (with the edge switch) the pairs of edges whose arcs cross on
// the Gauss map, the best of them chosen with a bias toward faces.
// 0x8CC1F0: A's faces against B: for each face of A (its plane into the world by A's frame), B's
// point furthest along the face's inverted normal (in B's frame, the first of equals), its
// separation from the plane; the first positive one ends the search; else the largest
struct FaceQuery {
    f32 separation = -3.4028235e38f;
    i32 face = -1;
};

FaceQuery queryFaces(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b);

// 0x8CBC80: the pairs of edges (in B's frame: A's frame through B's inverse, 0x8DF2E0, 0x88C560)
// whose arcs on the Gauss map cross (both tests above 1e−6 in magnitude), their axis (the edges'
// cross product, normalised, out of A by A's two faces' normals; none below 0.001 long) and the
// separation along it; the largest negative one
struct EdgeQuery {
    f32 separation = -3.4028235e38f;
    i32 edgeA = -1, edgeB = -1;
};

EdgeQuery queryEdges(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b);

// 0x8B86B0: the axis: 3 separated (A's face, or B's when A's isn't), 2 an edge pair (with the
// edge switch, when the edges' separation beats both faces' × 0.98 + 0.01), 0 A's face (when it
// beats B's × 0.98 + 0.01), 1 B's face
struct SatResult {
    i32 type = 0;
    i32 a = -1;  // A's face (types 0, 3) or edge (2)
    i32 b = -1;  // B's face (types 1, 3) or edge (2)
    f32 separation = 0;
};

SatResult querySat(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b, bool edges);

// The convex routines' face clipping (docs/formats/motion_library.md 8.4): an incident polygon
// clipped by a reference face's side planes, then the points below the reference plane kept with
// their separations. The polytope pairs (0x894190) and the box pair (0x927D10) share it.
// A point of a clipped polygon: its position and, in the w lane, a feature id (the incident
// polygon's makers write it: 0x893A20, 0x926FE0; a crossing takes the outside point's)
struct ClipPoint {
    f32 x = 0, y = 0, z = 0;
    u32 w = 0;
};

// A clip plane: the inside is n·p ≤ d
struct ClipPlane {
    Vec3 n;
    f32 d = 0;
};

constexpr u32 kClipMax = 0x80;  // the clip's buffers (0x90F920)

// 0x90F9D0: the polygon clipped by a plane (Sutherland–Hodgman; a distance within 1e−5 counts as
// 0, the inside the distances' sign bit clear), a crossing's point between the two and the feature
// id of the one outside. Returns the output's count.
u32 clipByPlane(ClipPoint* out, const ClipPoint* in, u32 n, const ClipPlane& plane);

// 0x90F920: the polygon clipped by each plane in turn, in place (nothing once fewer than three
// points stay). Returns the count.
u32 clipPolygon(ClipPoint* poly, u32 n, const ClipPlane* planes, u32 planeCount);

// 0x90FC70: the points on or below `plane` (their separations ((p.x·n.x − d) + p.y·n.y) + p.z·n.z,
// a separation's bits as an integer at most 0; 0x90FDF0) compacted with their separations into
// `sep`, a point within 1e−4 of an earlier one replaced by the last (0x9102F0), and with `reduce`
// four kept of more (0x90FED0 along the plane's normal). Returns the count.
u32 filterClipped(f32* sep, ClipPoint* poly, u32 n, const ClipPlane& plane, bool reduce);

// A box as the convex routines build it on the stack (0x8B8830 box–triangle, 0x92A530 box–capsule,
// 0x92CD00 box–hull): eight points {(hx, −hy, hz), (hx, −hy, −hz), (−hx, −hy, −hz), (−hx, −hy, hz),
// then the same with +hy}; six faces +x, −z, −x, +z, −y, +y (offsets the half extents) of four
// points each (0xCB27BC); twelve edges (0xDB5930, filled at the first call).
struct BoxPolytope {
    explicit BoxPolytope(Vec3 halfExtents);
    BoxPolytope(const BoxPolytope&) = delete;
    BoxPolytope& operator=(const BoxPolytope&) = delete;

    Vec3 points[8];
    PolytopeFace faces[6];
    Polytope polytope;  // its arrays point into this object
};

}  // namespace LyN::MotionLibrary
