#pragma once

#include <vector>

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Queries/contact_shapes.h"
#include "MotionLibrary/Math.h"

// The contact queries against a triangle mesh (docs/formats/motion_library.md 7.1): 0x8C1E70 for a
// sphere, 0x8C22E0 for a capsule. The triangles the cast's swept box may meet (the mesh's tree,
// 0x886F60) are tried in order, each as a polytope (its plane and its three side planes, 0x8C74D0 /
// 0x8C7890) against the cast shape like a box's face (contact_polytope.h), the capsule's falling back
// to the GJK distance of the triangle and its axis (0x8BD7D0); the contacts stop at the record's limit.
namespace LyN::MotionLibrary {

class ShapeMesh;
struct BoxCast;

// 0x8C1A00: a box (contact_box.h) against the mesh's triangles, each as 0x8C70D0 (below)
void contactsBoxMesh(const ShapeMesh& mesh, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

void contactsSphereMesh(const ShapeMesh& mesh, V4 centre, f32 radius, const CastMotion& motion,
                        std::vector<Contact>& out);
void contactsCapsuleMesh(const ShapeMesh& mesh, V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                         std::vector<Contact>& out);

// 0x8C74D0 / 0x8C7890: the cast against one triangle (its vertices scaled, w cleared); the contacts
// appended. Exposed for the exe's golden check (tools/motion_ccd_golden.py)
void contactsSphereTriangle(const V4 tri[3], V4 centre, f32 radius, const CastMotion& motion,
                            std::vector<Contact>& out);
void contactsCapsuleTriangle(const V4 tri[3], V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                             std::vector<Contact>& out);

// 0x8C70D0: the box against one triangle: the face turned away from the box's centre and the
// silhouette edges against it, failing that the GJK distance of the triangle and the box (0x8BD6D0,
// 0x8B1560)
void contactsBoxTriangle(const V4 tri[3], const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

}  // namespace LyN::MotionLibrary
