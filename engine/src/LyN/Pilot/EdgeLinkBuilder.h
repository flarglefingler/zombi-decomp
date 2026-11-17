#pragma once

#include <memory>
#include <vector>

#include "Pilot/NavLinks.h"
#include "Pilot/NavMesh.h"
#include "Pilot/Geometry.h"

// EdgeLinkBuilder (header): EdgeLinkBuilder.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EdgeLinkBuilder.h                  EdgeLinkBuilder
//   EdgeLinkGeometry.h                 (no class of its own)

namespace LyN::Pilot {

class NavMeshManager;

// Pilot's segment links ("edge links", the descriptor's kind 1: two segments, each a pair of
// endpoints, that the A* may jump between). A segment link becomes many navlinks: the triangles
// along each segment give sub-segments, and every source sub-segment is linked to every
// destination one. 0x44CA90 builds them (called by 0x433B90 for NavMeshManager vt+0x7C); the
// sections are 0x44D2F0 (the triangles along a segment), 0x44DB50 (the sub-segments), 0x44D5A0
// (the covered ones dropped), 0x44E350 / 0x44DFD0 (the pairs). docs/formats/nav.md 3.7.
class EdgeLinkBuilder {
public:
    explicit EdgeLinkBuilder(const NavMeshManager& meshes) : meshes_(meshes) {}

    // The links of one descriptor, in the order the exe registers them (a pair's sides oriented,
    // a pair already made refused by its hash). False, with a warning as the exe's, when the
    // segments' triangles aren't found or no pair gives a link.
    bool build(const NavLinkDesc& desc, std::vector<std::unique_ptr<NavLink>>* out) const;

private:
    const NavMeshManager& meshes_;
};

// The geometry of Pilot's segment links (0x44CA90's callees): tests between a link's segment and a
// triangle, each as the exe computes it. docs/formats/nav.md 3.7.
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
