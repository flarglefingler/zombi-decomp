#pragma once

#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Collision/Gjk.h"

// ContactQueries (header): the contact queries the CCD pass casts (a sphere, a capsule or a box of a fast body against
// the world's bodies) and the routines under them.
//   ContactQuery,
//   ContactHit       one cast and one hit of it; runContactQuery walks the broadphase's candidates
//   BoxCast,
//   BoxEdge          a cast box as the five vectors of the routines, and its silhouette edges (silhouetteEdges,
//                    boxAgainstFace)
//   CastMotion       the cast's direction, length, limit and material that the shape routines read
//   roundContact     the one contact of two round shapes by their GJK distance
//   contactsSphere,
//   contactsCapsule,
//   contactsBox      the cast shape against one target shape, by the target's type
//   boxDescriptor,
//   boxDescriptorIn  the cast box's descriptor, in the world and in a shape's frame
// Was: contact_query.h (ContactQuery, ContactHit), contact_box.h (BoxCast, BoxEdge), contact_round.h,
// contact_shapes.h (CastMotion), box_descriptor.h.
// Specified in docs/formats/motion_library.md 7.1.

namespace LyN::MotionLibrary {

// The most contacts one contact query returns, and one shape routine stops at (the record's +0x50, 0x8E0DA0: 30)
constexpr u32 kMaxContactQueryHits = 30;

// The edges of a box (0x8BA300, the table 0xCB2750): the most silhouette edges there can be
constexpr u32 kBoxMaxSilhouetteEdges = 12;

// The GJK walk's iteration limit of every distance the contact queries ask for
constexpr i32 kContactQueryGjkIterations = 16;

class Body;
class Entity;
class World;
struct Material;
class Shape;
struct BoxCast;

// The contact queries the CCD pass casts (docs/formats/motion_library.md 7.1): a small shape of a
// fast body (a sphere, a capsule or a box) in the world's bodies, asking each shape that passes the
// groups' rules for its contacts with it. They are the sphere (0x90E250, queue 0x8D1FE0 -> 0x8D63E0
// -> 0x8D7E70 -> 0x8D2E10 -> 0x8D4CF0 per body -> 0x8DE890 per shape -> 0x8C6C60), capsule
// (0x90E1A0, 0x8D1860 -> 0x8D5F50 -> 0x8D78A0 -> 0x8D2B70 -> 0x8D3DB0 -> 0x8DE410 -> 0x8C6EC0) and
// box (0x90E0F0, 0x8D1360 -> 0x8E1150 -> 0x8D5C30 -> 0x8D7490 -> 0x8D29B0 -> 0x8D3510 -> 0x8DE060 ->
// 0x8C6A00) records, with the flags 0x80000004 (the groups' rules in place of the query flags; every
// triangle of a mesh) and at most 30 contacts. Unlike the library's sweeps (Sweeps.cpp) they
// return the shapes' contacts one by one, unsorted, as 0x5C-byte records.
//
// The shape routines take the cast shape in the target's frame together with the cast's direction
// and length (the record's +0x60 / +0x6C, which the plane routines read: a ray from the shape's
// centre along the motion, 0x894450); a box's routines don't read them but for a mesh's triangles
// (docs/deviations.md T54).
struct ContactQuery {
    enum class Kind { Sphere, Capsule, Box };
    Kind kind = Kind::Sphere;

    // The block 0x90E760 copies to record +0x10: the flags (0x80000004), the cast shape's entry's
    // group, rules, local group and local rules (+0x18 ...) and, at +0x48, the entity of the cast
    // body (the "same entity" test of the rules)
    FilterMasks masks;
    const Entity* entity = nullptr;

    // The cast shape's material (the record's +0x30 / +0x38: its group and rules, which every target
    // shape's material and each mesh triangle's own must meet, 0x8E1020)
    const Material* material = nullptr;
    u32 maxHits = kMaxContactQueryHits;  // record +0x50
    SphereDescriptor sphere;
    CapsuleDescriptor capsule;
    BoxDescriptor box;  // (a 0xF0-byte record, 0x90E0F0, queue 0x8D1360)
};

// A hit as the CCD pass reads its 0x5C record (0x8D9980): +8 the body, +0x18 the point on the
// target's surface (the contact's second point), +0x30 the normal turned (from the target to the
// cast shape), +0x54 the contact's depth (its separation, positive when apart)
struct ContactHit {
    Body* body = nullptr;
    u32 entry = 0;
    Vec3 point;
    Vec3 normal;
    f32 depth = 0;
};

// 0x8D63E0 / 0x8D5F50 for a record in mode 1 (the world): the broadphase's candidates (0x913A60 with
// the rules filter of 0x90F2B0), each tested (0x8D4CF0 / 0x8D3DB0), the hits in discovery order
std::vector<ContactHit> runContactQuery(const World& world, const ContactQuery& query);

// The CCD pass' box cast against a polytope face (docs/formats/motion_library.md 7.1): the box in the
// target's frame as the five vectors 0x8DEE60 hands to 0x8C6A00 (its axes, its centre and its half
// extents, the w lanes cleared), against a face as a plane and its side planes (ContactMeshQueries.h).
// Unlike the sphere's and the capsule's it doesn't read the cast's direction: the contacts are the
// box's six silhouette edges seen along the face's normal, clipped to the face and measured above it.
struct BoxCast {
    V4 x, y, z;       // the axes (rows of the box's frame in the target's)
    V4 centre;        // +0x30 of the five vectors
    V4 halfExtents;
};

struct BoxEdge {
    V4 p0, p1;
};

// The contact queries' shape routines (docs/formats/motion_library.md 7.1), dispatched on the
// target's type like 0x8C6C60 (a sphere cast) and 0x8C6EC0 (a capsule cast): the cast shape and
// the target in the target's frame, the cast's direction and length (the record's +0x60 / +0x6C
// after the descriptor went into the frame). The contacts go to `out` (0x30 bytes each as the pair
// routines write them: the normal, the separation, the point on the cast shape at +0x10, the one on
// the target at +0x20); the routines before the target's type is decoded give none.
struct CastMotion {
    V4 dir;                              // record +0x60, the w lane cleared
    f32 length = 0;                      // +0x6C
    u32 maxHits = kMaxContactQueryHits;  // +0x50: the contacts a routine stops at (0x8E0DA0)

    // The cast shape's box in the target's frame (the descriptor's, 0x8E1C50 / 0x8E19F0): its centre
    // and half extents max - (min + max) * 0.5, which a mesh's tree is asked with (0x886F60)
    Vec3 boxCentre, halfExtent;

    // The cast shape's material (the record's +0x30 / +0x38 hold its group and rules): a mesh's
    // triangles with a material of their own are tested against it (null: no test)
    const Material* castMaterial = nullptr;
};

// 0x8BA300: the box's corners (the signs of the table 0xD25180 ... 0xCB2860 times the half extents,
// through the axes, plus the centre), the two furthest along `normal` (the strictly greater first: the
// first of equals), and the edges of the table 0xCB2750 that touch neither of them, in the table's
// order. Returns their number (at most 12, kBoxMaxSilhouetteEdges).
u32 silhouetteEdges(const BoxCast& box, V4 normal, BoxEdge out[kBoxMaxSilhouetteEdges]);

// 0x894640: each silhouette edge along `normal` clipped by the side planes (as the capsule's axis is,
// ContactMeshQueries.h) and, with both ends left, measured above the face plane (0x8E0DA0, radius
// `radius`); stops at the record's limit. Appends to `out`; returns its size (the count a caller
// compared with the size before)
size_t boxAgainstFace(const CastMotion& motion, const BoxCast& box, V4 normal, const V4* sides, u32 count, V4 plane,
                      f32 radius, std::vector<Contact>& out);

// The contact of two round shapes by their GJK distance (0x8BC7A0 sphere–sphere, 0x8BD5D0
// sphere–capsule, 0x8BCD50 capsule–sphere, 0x8BD040 capsule–capsule: one body, four distances).
// `gjk` is the distance of the target (A, still, radius `targetRadius`) and the cast shape (B, radius
// `castRadius`). Apart by more than 1e−5 ((distance − castRadius) − targetRadius) they give one contact:
// the separation, the normal from the target to the cast shape ((onA − onB) / distance), the surface
// point on the cast shape at +0x10 (castRadius·n + onB) and the one on the target at +0x20
// (−targetRadius·n + onA); touching or overlapping, none.
// Returns the contact count (0 or 1) and writes `out` when it is 1
u32 roundContact(const GjkResult& gjk, f32 targetRadius, f32 castRadius, Contact& out);

// 0x8C6C60: a sphere (its centre in the target's frame, the radius) against `target`
void contactsSphere(const Shape& target, V4 centre, f32 radius, const CastMotion& motion, std::vector<Contact>& out);

// 0x8C6EC0: a capsule (its axis' ends `axisStart`, `axisEnd` in the target's frame, the radius)
void contactsCapsule(const Shape& target, V4 axisStart, V4 axisEnd, f32 radius, const CastMotion& motion,
                     std::vector<Contact>& out);

// 0x8C6A00: a box (its axes, centre and half extents in the target's frame, as a BoxCast) against
// `target`; the cast's direction and length only reach a mesh's candidates
void contactsBox(const Shape& target, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

// The box the CCD pass casts (docs/formats/motion_library.md 7.1): its descriptor, 0x87CD10 from the
// box's frame (the entry's frame in the world, rows X, Y, Z and the centre T), its half extents, the
// cast's unit direction and length, and the same descriptor brought into a target shape's frame
// (0x8E1690).
// 0x87CD10: the axes, the centre and the half extents as given, the direction and length, and the AABB
// the centre ∓ ((|Z.i|·he.z) + ((|X.i|·he.x) + (|Y.i|·he.y))) per axis i
BoxDescriptor boxDescriptor(const Transform& frame, Vec3 halfExtents, Vec3 dir, f32 length);

// 0x8E1690: the descriptor in `frame` (a shape's, in the world): the centre (c·f.x, c·f.y,
// c·f.z) plus −(f.t·f.x, f.t·f.y, f.t·f.z) (c: the descriptor's centre, f: `frame`), the axes and the
// direction through the inverse rotation, the AABB of the result made as 0x87CD10 does
BoxDescriptor boxDescriptorIn(const BoxDescriptor& descriptor, const Transform& frame);

}  // namespace LyN::MotionLibrary
