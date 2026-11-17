#include "Motion/physics_shape.h"

#include "Gear/Logging/NanTrace.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/MotWorld.h"
#include "Motion/collision_group.h"
#include "Motion/physics_body.h"

namespace LyN::Motion {

namespace {

LyN::MotionLibrary::ShapeEntry& entryOf(PhysicsBody& b, u32 i) { return b.library().entries()[i]; }

// The setters' tail: the proxy's ORs and flags (0x879440 and the like), the body woken when its
// entity is in a world (0x890C60)
void refresh(PhysicsBody& b) {
    b.library().updateFilter();
    if (LyN::MotionLibrary::World* w = b.library().world()) w->wakeBody(b.library());
}

}  // namespace

u32 PhysicsShape::type() const {
    // 0x87AC80
    const LyN::MotionLibrary::Shape* s = entryOf(body_, entry_).shape.get();
    const u32 t = s ? s->type() & 0x7FFF : 0;
    return 2 <= t && t <= 7 ? t - 1 : 0;
}

void PhysicsShape::setTransform(const Gear::Mat4& m) {
    // 0x7A0100 -> 0x87B4A0
    Gear::nanTraceCheck("PhysicsShape::setTransform", m.m, 16);
    body_.library().setShapeTransform(entry_, LyN::MotionLibrary::Transform::fromMat4(m), true);
    if (LyN::MotionLibrary::World* w = body_.library().world()) w->wakeBody(body_.library());
}

void PhysicsShape::setCapsuleHalfLength(f32 h) {
    // 0x736070
    Gear::nanTraceCheck("PhysicsShape::setCapsuleHalfLength", &h, 1);
    LyN::MotionLibrary::setCapsuleHalfLength(body_.library(), entry_, h);
}

void PhysicsShape::setRadius(f32 r) { LyN::MotionLibrary::setSphereRadius(body_.library(), entry_, r); }

void PhysicsShape::setHalfExtents(Gear::Vec3 h) { LyN::MotionLibrary::setBoxHalfExtents(body_.library(), entry_, h); }

bool PhysicsShape::containsPoint(Gear::Vec3 p) const { return body_.library().containsPoint(entry_, p); }

void PhysicsShape::setGroup(u32 group, bool fromTable) {
    // 0x79FE10
    const u64 bit = u64(i64(i32(1u << (group & 0x1F))));  // 1 << g, sign-extended into the high word
    entryOf(body_, entry_).group = bit;  // 0x87B1D0
    refresh(body_);
    if (fromTable) setRules(groupRules(this->group()));  // 0x735B60 -> 0x6451C0 -> 0x79FF60
    swapRagdollGroup(body_.keyframed());                 // 0x7A0320 (the body's vt+0x100)
}

u32 PhysicsShape::group() const {
    // 0x7A03B0's vt+0x38: the entry's group bits shifted down until nothing's left (0x735B60)
    u64 g = entryOf(body_, entry_).group;
    u32 n = 0;
    while ((g >>= 1) != 0) n++;

    return n;
}

void PhysicsShape::swapRagdollGroup(bool keyframed) {
    // 0x7A0320
    const u32 g = group();
    if (g == 4) {
        if (keyframed) setGroup(5, true);
    } else if (g == 5 && !keyframed) {
        setGroup(4, true);
    }
}

void PhysicsShape::setRules(u64 rules) {
    entryOf(body_, entry_).rules = rules;  // 0x87B6B0
    refresh(body_);
}

void PhysicsShape::setLocalGroup(u32 group) {
    entryOf(body_, entry_).localGroup = 1u << (group & 0x1F);  // 0x87B390
    refresh(body_);
}

void PhysicsShape::setLocalRules(u32 rules) {
    entryOf(body_, entry_).localRules = rules;  // 0x87B430
    refresh(body_);
}

void PhysicsShape::setQueryFlags(u64 flags) {
    entryOf(body_, entry_).queryFlags = flags;  // 0x87B640 (no wake)
    body_.library().updateFilter();
}

void PhysicsShape::setDetects(bool on) {
    // 0x79FFB0 -> 0x87B290 (0x87A2C0: the entry's bit 0x4, the proxy's "no detection" flag); unless the
    // entry already collides and detects as asked (0x87AFF0)
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (detects() == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Detects : e.flags & ~LyN::MotionLibrary::ShapeEntry::Detects);
    refresh(body_);

    // Switching it on makes its body ignore what it overlaps (0x726080, only with the .mtn flag 0x800)
    if (on) body_.ignoreOverlappedBodies();
}

bool PhysicsShape::detects() const {
    const u8 f = body_.library().entries()[entry_].flags;
    return (f & LyN::MotionLibrary::ShapeEntry::Collidable) && (f & LyN::MotionLibrary::ShapeEntry::Detects);
}

void PhysicsShape::setReports(bool on) {
    // 0x7A01E0 -> 0x87B2C0: the entry's bit 0x8, then +0x6E bit 0 when no entry reports
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (bool(e.flags & LyN::MotionLibrary::ShapeEntry::Reports) == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Reports : e.flags & ~LyN::MotionLibrary::ShapeEntry::Reports);
    refresh(body_);
}

void PhysicsShape::setFlag10(bool on) {
    // 0x7A0040 -> 0x87B330: the entry's bit 0x10 and the body's +0x6C bit 0 (the world's event 4 / 5:
    // the CCD pass, MotionLibrary/Queries/CcdPass.h, casts the bodies with the bit)
    LyN::MotionLibrary::ShapeEntry& e = entryOf(body_, entry_);
    if (bool(e.flags & LyN::MotionLibrary::ShapeEntry::Flag10) == on) return;
    e.flags =
        u8(on ? e.flags | LyN::MotionLibrary::ShapeEntry::Flag10 : e.flags & ~LyN::MotionLibrary::ShapeEntry::Flag10);
    body_.library().updateCcd();
}

}  // namespace LyN::Motion
