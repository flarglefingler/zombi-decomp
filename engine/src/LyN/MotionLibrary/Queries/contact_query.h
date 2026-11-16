#pragma once

#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/Collision/collision_filter.h"
#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Queries/query_record.h"

// The contact queries the CCD pass casts (docs/formats/motion_library.md 7.1): a small shape of a
// fast body (a sphere, a capsule or a box) in the world's bodies, asking each shape that passes the
// groups' rules for its contacts with it. They are the sphere (0x90E250, queue 0x8D1FE0 -> 0x8D63E0
// -> 0x8D7E70 -> 0x8D2E10 -> 0x8D4CF0 per body -> 0x8DE890 per shape -> 0x8C6C60), capsule
// (0x90E1A0, 0x8D1860 -> 0x8D5F50 -> 0x8D78A0 -> 0x8D2B70 -> 0x8D3DB0 -> 0x8DE410 -> 0x8C6EC0) and
// box (0x90E0F0, 0x8D1360 -> 0x8E1150 -> 0x8D5C30 -> 0x8D7490 -> 0x8D29B0 -> 0x8D3510 -> 0x8DE060 ->
// 0x8C6A00) records, with the flags 0x80000004 (the groups' rules in place of the query flags; every
// triangle of a mesh) and at most 30 contacts. Unlike the library's sweeps (world_sweeps.cpp) they
// return the shapes' contacts one by one, unsorted, as 0x5C-byte records.
//
// The shape routines take the cast shape in the target's frame together with the cast's direction
// and length (the record's +0x60 / +0x6C, which the plane routines read: a ray from the shape's
// centre along the motion, 0x894450); a box's routines don't read them but for a mesh's triangles
// (docs/deviations.md T54).
namespace LyN::MotionLibrary {

class Body;
class Entity;
class World;
struct Material;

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
    u32 maxHits = 30;  // record +0x50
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
std::vector<ContactHit> runContactQuery(const World& world, const ContactQuery& q);

}  // namespace LyN::MotionLibrary
