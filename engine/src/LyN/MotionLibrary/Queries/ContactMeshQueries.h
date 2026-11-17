#pragma once

#include <vector>

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Queries/ContactQueries.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

// ContactMeshQueries (header): the contact queries of a sphere, a capsule and a box against a triangle mesh, and the
// face routines they and the box queries share.
//   - contactsSphereMesh, contactsCapsuleMesh, contactsBoxMesh: a cast against every triangle the mesh's tree gives
//     (0x8C1E70, 0x8C22E0, 0x8C1A00); contactsSphereTriangle, contactsCapsuleTriangle, contactsBoxTriangle: one triangle.
//   - boxFace, boxFacePlane, sphereAgainstFace, segmentAgainstFace: a face of a convex polytope (a box's, a
//     triangle's) as a plane and its side planes, against a sphere or a capsule's axis.
//   - segmentCandidates, sweptCandidates: the triangles of a mesh a cast may meet, in the tree's order.
// Was: contact_mesh.h (the mesh queries), contact_polytope.h (BoxFace and the face routines), mesh_candidates.h
// (segmentCandidates, sweptCandidates).
// Specified in docs/formats/motion_library.md 7.1.

namespace LyN::MotionLibrary {

class ShapeMesh;
struct BoxCast;

// The contact queries against a triangle mesh (docs/formats/motion_library.md 7.1): 0x8C1E70 for a
// sphere, 0x8C22E0 for a capsule. The triangles the cast's swept box may meet (the mesh's tree,
// 0x886F60) are tried in order, each as a polytope (its plane and its three side planes, 0x8C74D0 /
// 0x8C7890) against the cast shape like a box's face (BoxFace, below), the capsule's falling back
// to the GJK distance of the triangle and its axis (0x8BD7D0); the contacts stop at the record's limit.
void contactsSphereMesh(const ShapeMesh& mesh, V4 centre, f32 radius, const CastMotion& motion,
                        std::vector<Contact>& out);
void contactsCapsuleMesh(const ShapeMesh& mesh, V4 start, V4 end, f32 radius, const CastMotion& motion,
                         std::vector<Contact>& out);

// 0x8C1A00: a box (ContactQueries.h) against the mesh's triangles, each as 0x8C70D0 (below)
void contactsBoxMesh(const ShapeMesh& mesh, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

// 0x8C74D0 / 0x8C7890: the cast against one triangle (its vertices scaled, w cleared); the contacts
// appended. Exposed for the exe's golden check (tools/motion_ccd_golden.py)
void contactsSphereTriangle(const V4 triangle[3], V4 centre, f32 radius, const CastMotion& motion,
                            std::vector<Contact>& out);
void contactsCapsuleTriangle(const V4 triangle[3], V4 start, V4 end, f32 radius, const CastMotion& motion,
                             std::vector<Contact>& out);

// 0x8C70D0: the box against one triangle: the face turned away from the box's centre and the
// silhouette edges against it, failing that the GJK distance of the triangle and the box (0x8BD6D0,
// 0x8B1560)
void contactsBoxTriangle(const V4 triangle[3], const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

// The contact queries' polytope routines (docs/formats/motion_library.md 7.1): a face of a convex
// polytope (a box's, a hull's, a triangle's) as a plane (n.xyz, d in w: points above it have
// n·p − d > 0) and the planes of its sides (outward, a point inside the face's outline is below them
// all), against a sphere or a capsule's axis.
// 0x8D0970: the face of a box (half extents `he`, `halfExtents`) a point is nearest to among the slabs it is
// outside of (the least excess |p| − he above 0; the x axis when it is inside all three, then the
// first of equals) and its four side planes (the other two axes, + then −, d = Σ he·dir², the sum
// (y + x) + z); `normal` is the face's axis turned to the point's side (each lane by the sign of
// p·axis, so a lane of 0 gives −0)
struct BoxFace {
    V4 normal;
    V4 sides[4];
    u32 count = 0;
};

BoxFace boxFace(V4 point, V4 halfExtents);

// A face plane from a unit normal and its offset on the box: Σ he·n², the products (n·he)·n summed
// z + (x + y) (0x8BA990, 0x8BAB70, 0x8BA730)
V4 boxFacePlane(V4 normal, V4 halfExtents);

// 0x894450: a sphere (its centre in the face's frame, the radius) swept along the cast's direction:
// the time t at which the ray from the centre meets the face plane, (d − p·n) / (dir·n) (no contact
// when the ray is parallel, |dir·n| ≤ 1e−5, when t is under the radius or past the cast's length,
// or when the point p + dir·t is above any side plane). The contact: the normal the direction, the
// separation t − radius, the sphere's point p + dir·radius at +0x10 and the face's p + dir·t at
// +0x20. Appends to `out`
void sphereAgainstFace(const CastMotion& motion, V4 centre, const V4* sides, u32 count, V4 face, f32 radius,
                       std::vector<Contact>& out);

// 0x894950 with 0x8E0DA0: the capsule's axis `start`–`end` (p0–p1) clipped by the side planes (the points inside
// kept, a crossing point replacing the one outside), and, when both ends are left, a contact for each
// end above the face plane by more than the radius: the normal −n, the separation s − radius (s the
// end's height above the face), the end's surface point p − n·radius at +0x10 and its foot on the
// face p − n·s at +0x20. Returns whether a contact was added
bool segmentAgainstFace(const CastMotion& motion, V4 start, V4 end, const V4* sides, u32 count, V4 face, f32 radius,
                        std::vector<Contact>& out);

// The triangles of a mesh a cast may meet: the rays' (0x8881A0, 0x8883A0), the sweeps' (0x8C5230,
// 0x8C5D10, 0x8C3250, 0x8C3BF0, 0x8C2750, 0x8C4610) and the contact queries' (0x8C1A00, 0x8C1E70,
// 0x8C22E0), which all ask the mesh's tree (0x886F60) the same way: the segment from `origin` along
// `direction` (dir) x `length`, grown by `extents`, in the shape's scaled frame (mesh_tree.h). The tree's own order
// is the order they are tested in, which the contact queries' limit on their contacts and the
// sweeps' equal keys show.
// The first call's room is 0x80 and the second's every triangle when the first fills (0x8881A0's
// pattern): the second call gives the same list, longer, so one call for all of them
inline std::vector<u16> segmentCandidates(const ShapeMesh& mesh, Vec3 origin, Vec3 direction, f32 length,
                                          Vec3 extents) {
    const MeshData& data = *mesh.data;
    std::vector<u16> candidates(data.triangles().size());

    if (const MeshTree* tree = data.tree()) {
        candidates.resize(tree->querySegment(origin, direction, length, extents, mesh.scale, u32(candidates.size()),
                                             candidates.data()));
        return candidates;
    }

    // [I] A mesh of fewer than two triangles has no tree (the exe's build reads past its arrays for
    // one): its triangle, if it has one, is the candidate
    for (size_t i = 0; i < candidates.size(); i++) candidates[i] = u16(i);

    return candidates;
}

template <class Fn>
inline void sweptCandidates(const ShapeMesh& mesh, Vec3 origin, Vec3 direction, f32 length, Vec3 extents, Fn&& fn) {
    for (u16 triangle : segmentCandidates(mesh, origin, direction, length, extents)) fn(u32(triangle));
}

}  // namespace LyN::MotionLibrary
