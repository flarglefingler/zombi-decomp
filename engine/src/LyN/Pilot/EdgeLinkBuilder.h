#pragma once

#include <memory>
#include <vector>

#include "Pilot/Geometry.h"
#include "Pilot/NavLinks.h"
#include "Pilot/NavMesh.h"

// EdgeLinkBuilder (header): the builder of Pilot's segment links, and the geometry tests it is made of.
//   EdgeLinkBuilder  one navlink descriptor of kind 1 (two segments) into its navlinks (0x44CA90).
//   (free functions) the tests between a link's segment and a triangle, each as the exe computes it; NavMesh's box
//                    query uses boxMeetsTriangle, and the exe-comparison tool (Host/Tools/nav_edge_check) all of them.
// Was: EdgeLinkBuilder.h (the builder), EdgeLinkGeometry.h (the geometry tests: the second block below).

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
// (The exe's a, b, c, l are segmentStart, segmentEnd, point, length.)
bool segmentCovers(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& point, u8* count, Vec4* last,
                   f32 length);

// 0x44DA90: the segment (a, b) of length len and the edge (v0, v1) of length elen overlap along
// their length: each one's ends against the other
// (a, b, v0, v1, len, elen are segmentStart, segmentEnd, edgeStart, edgeEnd, length, edgeLength.)
bool segmentsOverlap(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& edgeStart, const Vec4& edgeEnd,
                     f32 length, f32 edgeLength);

// 0x44ECE0: where the segment (a, b), of unit direction dir and length len, leaves the triangle v:
// its crossings with the edges, or the edge it runs along, into pts[*count..1]. True once two points
// are held.
// (a, b, dir, len, v, pts are segmentStart, segmentEnd, direction, length, vertices, points.)
bool clipEdges(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& direction, f32 length,
               const Vec4 vertices[3], u8* count, Vec4 points[2]);

// 0x44F100: failing that, a border edge (no neighbour across it) within 30 degrees of the segment that
// it overlaps is the sub-segment: p0 and p1 its ends
// (a, b, dir, len, p0, p1 are segmentStart, segmentEnd, direction, length, start, end.)
bool borderEdge(const NavMesh& mesh, u16 triangle, const Vec4 vertices[3], const Vec4& segmentStart,
                const Vec4& segmentEnd, const Vec4& direction, f32 length, Vec4* start, Vec4* end);

// 0x402ED0 + 0x402CC0: the axes of the box about a segment of direction dir, the rows of the matrix
// whose second row is dir and whose third starts as the up axis (a diagonal along it), made orthonormal
void boxAxes(const Vec4& direction, Vec4 axis[3]);

// The triangle (v0, v1, v2) against the box (0x409690, as the box shape of 0x42DB60 asks it): the
// separating axis test, touching counts as meeting. [I] 0x409690 clips the triangle against the box slab
// by slab; the result is the same overlap test (tools/pilot_edge_golden.py checks it against the exe),
// not its operation order.
// (q, v0, v1, v2 are box, corner0, corner1, corner2.)
bool boxMeetsTriangle(const BoxQuery& box, const Vec4& corner0, const Vec4& corner1, const Vec4& corner2);

// 0x401B30 (the box 0x403040 makes, its axes normalised again by 0x405500): the box about the
// segment from `start`, of direction dir and length len, as wide as the radius; length and radius at
// least 5 cm. Only the box's fields are set.
// (dir, len, q are direction, length, box.)
void segmentBox(const Vec4& start, const Vec4& direction, f32 length, f32 radius, BoxQuery* box);

}  // namespace LyN::Pilot
