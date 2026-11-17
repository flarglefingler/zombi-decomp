#pragma once

#include <vector>

#include "MotionLibrary/Collision/Narrowphase.h"
#include "Gear/Types.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Math.h"

// Overlaps (header): the yes/no overlap tests of the pair table, and the overlap records of the zones.
//   - overlapShapes / overlapShapesQuery: whether two shapes at their frames overlap or touch (a zone's test, and a
//     world query's), one routine per pair of shape types.
//   - OverlapRecord: the note that a pair with a zone (a phantom body) overlaps, with linkOverlap / unlinkOverlap
//     putting it into both bodies' overlap rings.
//   - MeshOverlapFilter: which triangles of a mesh a mesh overlap routine tests (by a query's masks, or by the
//     materials' groups and rules).
//   - overlapMeshBox, overlapMeshSphere: a triangle mesh against a box, against a sphere.
//   - overlapTriangleBox: the separating-axis test of one triangle against a box, which overlapMeshBox runs per
//     triangle.
// Was: overlap_tests.h, overlap_record.h, overlap_mesh_box.h, overlap_mesh_sphere.h, overlap_mesh_filter.h,
// overlap_triangle_box.h.
// Specified in docs/formats/motion_library.md 8.4, 8.5 and 9.3 (and docs/deviations.md T60 for the pairs left out).

namespace LyN::MotionLibrary {

class Body;

// The pair algorithms' overlap tests (their vt+4; the dispatcher's table, 0x906720, one algorithm
// per pair of library types; docs/formats/motion_library.md 8.4, 8.5), which a zone's overlap records
// ask (0x88DF90, 0x88D900): whether the two shapes, at their frames, overlap or touch.
//
// Decoded: sphere–sphere (0x925EF0), sphere–capsule (0x926B10 -> 0x926970, and capsule–sphere's
// swap 0x907C00), capsule–capsule (0x92E470 -> 0x92E0A0), sphere–box (0x9265D0 -> 0x926450, and
// its swap 0x907AA0), box–box (0x92A050) and MPR (0x91ACF0, MotionLibrary/Collision/Gjk.h) for the
// box–capsule pair and every pair with a hull (their swaps likewise), and for a mesh with a sphere
// (0x91C940, swapped through 0x907940) or a box (0x91E730, through 0x907520) the routines
// overlapMeshSphere and overlapMeshBox with the zones' triangle filter. [I] A mesh with a capsule
// (0x920770) or a hull (0x924E20) and type 7's answer no overlap (docs/deviations.md T60).
bool overlapShapes(const CollisionPair& pair);

// The pair's vt+8, which a world query's overlap asks (0x8DEAF0, query flag 8 clear; the query's
// shape is A): for every pair but the meshes' the same test as vt+4 (the wrapper 0x91ACD0, or
// the swap of one); for a mesh with a box, 0x91EE90 (overlapMeshBox), and with a
// sphere, 0x91CF20 (overlapMeshSphere), which also filter the mesh's triangles by
// the query's material masks (the pair's vt+4, which the zones ask: overlapShapes). [I] The capsule's and the hull's
// (0x920EA0, 0x925560) answer no overlap: a query's shape is a sphere or a box, and the capsule
// overlap (physics::Interface vt+0xA8 / +0xAC) has no caller (docs/formats/motion_library.md 9.3)
bool overlapShapesQuery(const CollisionPair& pair, u32 materialAny, u32 materialAll);

// An overlap record (vtable 0xCB26CC, 0x48 bytes, made by 0x88B160, pooled by 0x88BE80; docs/
// formats/motion_library.md 8.5): the narrowphase's note that a pair with a zone (a phantom body)
// overlaps, kept instead of a contact record. Its bodies (+8, +0xC) and their serials (+0x10,
// +0x14), the shape pairs that overlap (+0x30 data, +0x34 count; each i | j << 16, A's entry and
// B's), its state (+0x3C) and whether this step's run touched it (+0x40). Both bodies keep it in
// their overlap ring (+0x64, the ring of type 0: the record's +0x18 / +0x1C next and previous in
// A's, +0x20 / +0x24 in B's).
struct OverlapRecord {
    // +0x3C: 0 the bodies began to overlap this step, 1 they still do, 2 they've parted (the record
    // is freed at the next run's start)
    enum State : u32 { kEntered = 0, kStaying = 1, kLeft = 2 };

    Body* bodyA = nullptr;  // +8
    Body* bodyB = nullptr;  // +0xC
    u32 serialA = 0;  // +0x10
    u32 serialB = 0;  // +0x14
    std::vector<u32> pairs;  // +0x30 / +0x34
    u32 state = kEntered;     // +0x3C (the constructor's −1, set at once by 0x88DF90)
    bool touched = false;    // +0x40

    // The shape pair's index in the list, or −1
    i32 find(u16 entryA, u16 entryB) const;

    // The pair taken out by moving the last one into its place (count−1, pairs[i] = pairs[count])
    void removeAt(u32 i);
};

// 0x903250(0): the record into both bodies' overlap rings. A ring's head is the body's +0x64; a
// record joins an empty ring as its head, else right after the head. As a list from the head:
// [head, newest, ..., oldest]
void linkOverlap(OverlapRecord& record);

// 0x903310(0): out of both rings; a body whose head it was gets the record before it (in the list,
// the last one moves to the front)
void unlinkOverlap(OverlapRecord& record);

// What the mesh overlap routines test a triangle's material against, in a mesh with per-triangle
// materials (a mesh without them keeps every triangle). The pair's two entries share the routine
// (docs/formats/motion_library.md 9.3):
//  - vt+8 (0x91EE90 for a box, 0x91CF20 for a sphere), which a query's overlap asks: the triangle
//    material's queriesFlags (+0x1C) against the query's two masks, a bit shared with `any` and all
//    of `all`;
//  - vt+4 (0x91E730 for a box, 0x91C940 for a sphere), which a zone's overlap asks: the materials'
//    own pair filter, the triangle's rules (+0x30 / +0x34) against the other shape's material's
//    group (+0x28 / +0x2C) or its rules against the triangle's group, either way on either word
//    (materialsMeet, MotionLibrary/Body.h).
struct MeshOverlapFilter {
    bool byGroups = false;  // vt+4; else vt+8
    u32 materialAny = ~0u;  // vt+8's masks
    u32 materialAll = 0;

    static MeshOverlapFilter query(u32 any, u32 all) { return {false, any, all}; }
    static MeshOverlapFilter pair() { return {true, ~0u, 0}; }

    // Whether a triangle of material `triangle` is tested against `other` (the pair's other shape)
    bool admits(const Material& triangle, const Shape& other) const {
        if (byGroups)
            return materialsMeet(other.hitMaterial() ? *other.hitMaterial() : Material::defaultMaterial(), triangle);
        const u32 flags = triangle.queriesFlags;
        return (materialAny & flags) != 0 && (flags & materialAll) == materialAll;
    }
};

// 0x91EE90: whether a triangle mesh (the pair's A) overlaps a box (its B), the pair routine a
// box query reaches for a mesh in its candidates' shapes (the box-mesh pair's vt+8, 0x908860,
// swaps the pair into it; docs/formats/motion_library.md 9.3). The box in the mesh's frame (the
// box's frame composed with the inverse of the mesh's, 0x8E1E30, 0x88C560) gives its box, divided
// by the mesh's scale, which the mesh's tree is asked for the triangles under (0x886F40); each
// triangle that passes the filter (a mesh with per-triangle materials only) has its
// points scaled, taken into the world (the mesh's frame), relative to the box's centre and into
// the box's frame, and 0x8CD280 (overlapTriangleBox) tests it. The first triangle that
// overlaps ends the test.
//
// The tree's walk (MotionLibrary/Shapes/MeshTree.h) gives the triangles in its order; the exe's 0x80-entry
// first pass and its full second pass (when the first fills: the same list, longer) are one call here.
// Whose triangles it tests depends on the pair's entry (MeshOverlapFilter above): vt+8 0x91EE90, a
// query's, by the query's material masks; vt+4 0x91E730, a zone's, by the materials' groups and
// rules. Checked bit for bit against the exe (tools/motion_mesh_golden.py, regress motion_mesh).
bool overlapMeshBox(const CollisionPair& pair, const MeshOverlapFilter& filter);

// 0x91CF20: whether a triangle mesh (the pair's A) overlaps a sphere (its B), the pair routine a
// query reaches for a mesh in its candidates' shapes (the sphere-mesh pair's vt+8, 0xCB30E0; the
// sphere-then-mesh order's wrapper, whose call is at 0x908DC9, copies the pair with the frames and
// shapes exchanged and passes the query's two material masks on; docs/formats/motion_library.md
// 9.3). The sphere in the mesh's frame (the sphere's frame composed with the inverse of the mesh's,
// 0x8E1E30, 0x88C560) gives its box (0x8EF400), divided by the mesh's scale, which the mesh's tree
// is asked for the triangles under (0x886F40); each triangle that passes the filter
// (a mesh with per-triangle materials only) has its points scaled, the point of it nearest the
// sphere's centre found (0x8CB7D0, CollideTriangle.h), and the pair overlaps when the
// centre's distance to it, squared (y² + x²) + z², is at most the radius squared. The first
// triangle that overlaps ends the test.
//
// The tree's walk (MotionLibrary/Shapes/MeshTree.h) gives the triangles in its order; the exe's 0x80-entry
// first pass and its full second pass (when the first fills: the same list, longer) are one call here.
// Whose triangles it tests depends on the pair's entry (MeshOverlapFilter above): vt+8 0x91CF20, a
// query's, by the query's material masks; vt+4 0x91C940, a zone's, by the materials' groups and
// rules. Checked bit for bit against the exe (tools/motion_mesh_golden.py, regress motion_mesh).
bool overlapMeshSphere(const CollisionPair& pair, const MeshOverlapFilter& filter);

// 0x8CD280: whether a triangle overlaps a box, the separating-axis test the library's mesh-against-
// box overlap (0x91EE90, overlapMeshBox above) runs on each triangle it keeps
// (docs/formats/motion_library.md 8.5). The points are in the box's frame, the box centred on the
// origin with half extents `half`. In the exe's order: the three edges against the X axis (the
// first with the triangle's first and last point only: its first edge is perpendicular to the axis),
// the Y axis, the Z axis (the box's axes crossed with the edges, 0x8D0B10), the box's own three
// axes (the triangle's extent in each against the half extent), then the triangle's plane (the
// distance of its first point from the origin against the box's reach along the normal). Every
// comparison is strict where a separation is declared (a touching triangle overlaps).
bool overlapTriangleBox(Vec3 point0, Vec3 point1, Vec3 point2, Vec3 half);

}  // namespace LyN::MotionLibrary
