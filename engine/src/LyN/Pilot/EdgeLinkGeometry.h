#pragma once

#include "Pilot/NavMesh.h"
#include "Pilot/Vec4.h"

// The geometry of Pilot's segment links (0x44CA90's callees): tests between a link's segment and a
// triangle, each as the exe computes it. docs/formats/nav.md 3.7.
namespace LyN::Pilot {

// 0x44D8E0: whether point c, seen from the segment (a, b), adds to the overlap the caller is
// counting. The points the ends or c's projection make are kept in `last`, up to two (`count`);
// `l` weighs the projection's distance from the nearer end. True for a projection well (over 2 cm)
// inside the segment, else the count being two.
bool segmentCovers(const Vec4& a, const Vec4& b, const Vec4& c, u8* count, Vec4* last, f32 l);

// 0x44DA90: the segment (a, b) of length len and the edge (v0, v1) of length elen overlap along
// their length: each one's ends against the other
bool segmentsOverlap(const Vec4& a, const Vec4& b, const Vec4& v0, const Vec4& v1, f32 len, f32 elen);

// 0x44ECE0: where the segment (a, b), of unit direction dir and length len, leaves the triangle v:
// its crossings with the edges, or the edge it runs along, into pts[*count..1]. True once two points
// are held.
bool clipEdges(const Vec4& a, const Vec4& b, const Vec4& dir, f32 len, const Vec4 v[3], u8* count, Vec4 pts[2]);

// 0x44F100: failing that, a border edge (no neighbour across it) within 30 degrees of the segment that
// it overlaps is the sub-segment: p0 and p1 its ends
bool borderEdge(const NavMesh& mesh, u16 tri, const Vec4 v[3], const Vec4& a, const Vec4& b, const Vec4& dir, f32 len,
                Vec4* p0, Vec4* p1);

// 0x402ED0 + 0x402CC0: the axes of the box about a segment of direction dir, the rows of the matrix
// whose second row is dir and whose third starts as the up axis (a diagonal along it), made orthonormal
void boxAxes(const Vec4& dir, Vec4 axis[3]);

// The triangle (v0, v1, v2) against the box (0x409690, as the box shape of 0x42DB60 asks it): the
// separating axis test, touching counts as meeting. [I] 0x409690 clips the triangle against the box slab
// by slab; the result is the same overlap test (tools/pilot_edge_golden.py checks it against the exe),
// not its operation order.
bool boxMeetsTriangle(const BoxQuery& q, const Vec4& v0, const Vec4& v1, const Vec4& v2);

// 0x401B30 (the box 0x403040 makes, its axes normalised again by 0x405500): the box about the
// segment from `start`, of direction dir and length len, as wide as the radius; length and radius at
// least 5 cm. Only the box's fields are set.
void segmentBox(const Vec4& start, const Vec4& dir, f32 len, f32 radius, BoxQuery* q);

}  // namespace LyN::Pilot
