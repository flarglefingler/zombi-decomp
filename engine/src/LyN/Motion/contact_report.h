#pragma once

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

// A body's contact report (0x7C bytes, vtable 0xCA2274, filled by 0x7A0990 from the library's
// contact, MotionLibrary/body_contacts.h; docs/formats/motion.md 4.7): its entity and body (+4, +8), shape
// (+0xC), its point in its body and in the world (+0x14, +0x20); the other body's the same (+0x38 ..
// +0x54); the normal from the body toward the other (+0x6C) and the separation (+0x78). The post
// frame makes one per other body a body touched (0x7995B0), which the effectors' contact triggers
// count and contact analysis reads.
namespace LyN::MotionLibrary {
struct BodyContact;
}

namespace LyN::Motion {

class PhysicsBody;

struct ContactReport final : public physics::Contact {
    PhysicsBody* body = nullptr;   // +8 (its entity +4)
    PhysicsBody* other = nullptr;  // +0x3C (+0x38)
    u16 shape = 0, otherShape = 0;  // +0xC, +0x40: the shapes' indices
    Gear::Vec3 local, point;             // +0x14, +0x20
    Gear::Vec3 otherLocal, otherPoint;   // +0x48, +0x54
    Gear::Vec3 normal;                   // +0x6C
    f32 separation = 0;                  // +0x78

    // 0x7A0990
    static ContactReport from(const LyN::MotionLibrary::BodyContact& c);

    // vt+0x20 (0x7A06D0 -> 0x647B30): the surface's sound id (a value of the Material switch): a ray
    // of `length` through the other body's point along the normal, from length/2 before it, through
    // the physics interface (world 0, the mask, one hit, context 0 run at once; docs/formats/
    // physics.md); 0 without a hit
    u32 surface(f32 length, u32 mask) const;

    // vt+0x28 (0x7A0890): the other body's (+0x3C) entity's (vt+4) owner (vt+4, 0x72DE60: its MTN
    // modifier), whose object the gamecode's reference (0x1000B810) resolves to. [I] The
    // reference's step through the modifier (its vt+0x14) isn't followed: the modifier's object
    // is what every reader takes it as (OBJ_MDFGet, OBJ_MdfByRankGet: the spitter's projectile,
    // 0x10049E70)
    OBJ* otherObjectGet() const override;
};

}  // namespace LyN::Motion
