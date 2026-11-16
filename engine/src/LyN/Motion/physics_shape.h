#pragma once

#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

// A body wrapper's shape (the engine's shape wrapper, 0x18 bytes: 0x735770 for a sphere, 0x735DB0
// a capsule, ...; its handle at +8 is the library body and the entry's index): what the .mtn
// shape's properties go through into the library's entry (0x7A7020 at the creation).
namespace LyN::Motion {

class PhysicsBody;
struct Shape;

class PhysicsShape {
public:
    // `data` is the .mtn shape it was made from; null for the zones' (a .zde shape, 0x75EC10)
    PhysicsShape(PhysicsBody& body, u32 entry, const Shape* data) : body_(body), entry_(entry), data_(data) {}

    PhysicsBody& body() const { return body_; }
    u32 entry() const { return entry_; }  // the library entry's index (+0xC)
    const Shape& data() const { return *data_; }
    bool hasData() const { return data_ != nullptr; }

    // vt+0xC (0x736470 -> 0x87AC80): the engine's type, the library's (& 0x7FFF) less one: 1 a
    // sphere, 2 a box, 3 a capsule, 4 a convex hull, 5 a triangle mesh, 6 type 7; 0 for another
    u32 type() const;

    // vt+0x1C (0x735C20 -> 0x7A0100): the entry's local transform from the 4x4's rows (0x79FA10)
    // through 0x87B4A0: the library body's vt+0x58 with its update, the body woken when its entity
    // is in a world (0x890C60). [I] Then 0x7A0530 on the wrapper's +4 object, null from its
    // construction (0x735DB0) and set by nothing traced: not mirrored (docs/deviations.md T60)
    void setTransform(const Gear::Mat4& m);

    // vt+0xA0 (0x736070 -> 0x87A5B0): a capsule's half length (mot::setCapsuleHalfLength)
    void setCapsuleHalfLength(f32 h);

    // vt+0x98 (a sphere's 0x736070 -> 0x87A5B0, a box's 0x736590 -> 0x87A510): its radius / its half extents
    void setRadius(f32 r);
    void setHalfExtents(Gear::Vec3 h);

    // vt+0x94 (0x736010 -> 0x87B020): a world point inside the shape (mot::Body::containsPoint)
    bool containsPoint(Gear::Vec3 p) const;

    // vt+0x34 (0x736040 -> 0x79FE10): the group's bit (0x87B1D0); with `fromTable` the group's
    // rules from the manager's table (0x735B60 -> 0x79FF60); then the ragdoll's swap for the body's
    // keyframed state (0x7A0320)
    void setGroup(u32 group, bool fromTable);

    // vt+0x38: the group (the highest bit of the entry's group, 0x87AB10)
    u32 group() const;

    // 0x7A0320: a shape in group 4 on a keyframed body goes to 5, one in 5 on a body that isn't
    // goes to 4, each with its table rules (docs/formats/motion.md 3)
    void swapRagdollGroup(bool keyframed);
    void setRules(u64 rules);          // vt+0x40 (0x79FF60 -> 0x87B6B0)
    void setLocalGroup(u32 group);     // vt+0x48 (0x79FEB0 -> 0x87B390: the bit 1 << group)
    void setLocalRules(u32 rules);     // vt+0x50 (0x79FF10 -> 0x87B430)
    void setQueryFlags(u64 flags);     // vt+0x58 (0x7A0180 -> 0x87B640)

    // vt+0x68 (0x79FFB0 -> 0x87B290): the entry's collision detection. Switching it on also makes the
    // body ignore what it overlaps (0x726080, PhysicsBody::ignoreOverlappedBodies)
    void setDetects(bool on);

    // vt+0x6C (0x736CD0 -> 0x87AFF0): the entry collides and detects (its bits 0x2 and 0x4)
    bool detects() const;
    void setReports(bool on);          // vt+0x60 (0x7A01E0 -> 0x87B2C0)
    void setFlag10(bool on);           // vt+0x70 (0x7A0040 -> 0x87B330)

private:
    PhysicsBody& body_;
    u32 entry_;
    const Shape* data_;
};

}  // namespace LyN::Motion
