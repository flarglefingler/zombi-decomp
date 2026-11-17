#pragma once

// The physics entity, its shapes and its joints: the engine's wrappers over the MotionLibrary (docs/formats/motion.md 4):
//   PhysicsEntity  the entity of a MOTION component, one per .mtn modifier (0x72CE40), with its library entity in
//                  world 0, its body wrappers, the world's lists (0x72F9A0) and the extraction (0x72D030, 0x730200);
//   PhysicsShape   a body wrapper's shape (0x735770, ...): the properties that go into the library's shape entry;
//   Joint          the joint wrapper (0x72AB70) with its motor state, and motorGain (0x72AC60) for its strength.
// Was: physics_entity.h / physics_entity.cpp, physics_shape.h / physics_shape.cpp, Joint.h / Joint.cpp,
// Extraction.cpp (the extraction functions of PhysicsEntity, docs/formats/motion.md 4.4).

#include <memory>
#include <string>
#include <vector>

#include "Abi/Physics.h"
#include "MotionLibrary/RigidBody.h"
#include "Motion/ContactReports.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"

namespace LyN::Motion {

class Modifier;
class PhysicsBody;
class PhysicsWorld;
struct MtnConstraint;
struct Shape;

}  // namespace LyN::Motion

namespace LyN::MotionLibrary {
class Body;
struct Constraint;
}  // namespace LyN::MotionLibrary

namespace LyN::Objects {
class GameObject;
}  // namespace LyN::Objects

namespace LyN::Zones {
class Modifier;
}  // namespace LyN::Zones

namespace LyN::Motion {

// A physics entity (0x72CE40 -> 0x72C0C0, 0x174 bytes, vtable 0xCA22A8; docs/formats/motion.md
// 4.1): one per .mtn modifier, with its library entity (+8) in world 0, its body wrappers, and what
// the frame's lists need. It is the physics::Entity the gamecode gets for an MTN modifier
// (physics::Interface vt+0x2C).
class PhysicsEntity final : public physics::Entity {
public:
    // 0x72CE40(name, world index): the library entity (0x877D10)
    PhysicsEntity(std::string name, u32 worldIndex);
    ~PhysicsEntity();
    PhysicsEntity(const PhysicsEntity&) = delete;
    PhysicsEntity& operator=(const PhysicsEntity&) = delete;

    Modifier* owner = nullptr;  // +4: the MTN modifier (vt+4)

    // The ZDE modifier of a zone's entity (vt+8, 0x72DEA0: the owner when it's a ZDE, class 0x13), whose
    // pre-frame is 0x75E4E0; null for an MTN's
    LyN::Zones::Modifier* zone = nullptr;

    // The object of its owner, the MTN modifier's or the zone's (+0x20); null for neither
    LyN::Objects::GameObject* ownerObject() const;
    LyN::MotionLibrary::Entity& library() { return library_; }

    // A body made for it (0x7250B0 / 0x724F00): its wrapper, which the entity keeps, and the
    // library body joins the library entity (0x8E43B0)
    PhysicsBody& addBody(std::unique_ptr<LyN::MotionLibrary::Body> body);

    // vt+0x14 (0x72DFA0): its library entity is in a world
    bool inWorld() const { return library_.world() != nullptr; }

    // vt+0x10: the world wrapper while inserted (+0x14), else null
    PhysicsWorld* world() const { return world_; }

    // The manager's world of its index (0x645820(+0x10)), which its lists are kept in
    PhysicsWorld& managerWorld() const;

    // vt+0x18 (0x72CC50): into its world: the library's (0x877A30), the lists, each body's lists
    void addToWorld();

    // vt+0x1C (0x72E3F0): out of it, the lists emptied
    void removeFromWorld();

    // 0x72F9A0: the world's entity lists (docs/formats/motion.md 3, The lists)
    void updateLists();

    // +0xC: the lists frozen (while the physics side is made, 0x750C90)
    bool listsFrozen() const { return frozen_; }
    void setListsFrozen(bool on) { frozen_ = on; }

    // The pre-frame drive (the world's +0xC list): the owner's 0x7521D0
    void prePhysics(f32 dt);

    u32 activationFrame = 0;  // +0x158: the manager's physics frame at the activation

    // +0x16C: m_skeletonExtractionPeriod (−1: none), +0x170 its timer
    f32 skeletonExtractionPeriod = -1;
    f32 extractionTimer = 0;

    // +0x18 .. +0x168: the contact analysis and its sounds (Motion/ContactReports.h)
    ContactAnalysis analysis;

    size_t bodyCount() const { return bodies_.size(); }  // vt+0x24 (0x72DC90)
    PhysicsBody& body(size_t index) { return *bodies_[index]; }  // vt+0x28 (0x72DCB0)

    // vt+0x3C (0x72DBB0): the box around its bodies enabled in the library (the first one's,
    // widened by each other's, 0x72E010); `minMax` untouched when none is
    void enabledBox(Gear::Vec3 minMax[2]) const;

    // The post-frame's passes over the entity: contact analysis (0x72F470) and its sounds (0x72FCF0)
    void analyzeContacts(f32 dt) { analysis.analyze(*this, dt); }
    void contactSounds() { analysis.playSounds(*this); }

    // vt+0x4C (0x72EEE0): the analysis on or off: each analysed body's contact reports (vt+0xEC),
    // the lists. vt+0x54 (0x72C580): a body analysed (appended; its contact reports on)
    void setContactAnalyze(bool on);
    void addAnalysedBody(u32 index);

    // The extraction (Motion/PhysicsEntity.cpp): vt+0x44 (0x72D030), the periodic one (0x730200, the
    // post-frame's list +0x4C, last to first)
    void extract();
    void extractPeriodically(f32 dt);

    // --- physics::Entity ---
    u32 bodyCountGet() const override { return u32(bodies_.size()); }
    physics::Body* bodyGet(u32 index) override;

    // vt+0x40 (0x72CD10): its MTN modifier's bodies each on their target (0x7508E0 -> 0x740350)
    void resetBodiesToTargets() override;

    // vt+0x48 (0x72CD40 -> the MTN modifier's 0x7A0DA0): an effector command
    void command(i32 command, f32 value) override;
    bool contactAnalyzeGet() const override { return analysis.on; }  // vt+0x50 (0x72DF80)
    void contactNormalGet(Gear::Vec3* out) const override { *out = analysis.found.normal; }
    u32 contactStateGet() const override { return analysis.state; }  // vt+0x7C (0x72DE20)

private:
    void extractTree(f32 factor, bool twoWay);                                         // 0x72CFB0
    void extractFrom(u32 index, bool clear, Gear::Vec3 reference, f32 factor, bool twoWay);  // 0x72D060

    LyN::MotionLibrary::Entity library_;  // +8
    u32 worldIndex_ = 0;                  // +0x10
    PhysicsWorld* world_ = nullptr;       // +0x14
    bool frozen_ = false;                 // +0xC
    std::vector<std::unique_ptr<PhysicsBody>> bodies_;
};

// A body wrapper's shape (the engine's shape wrapper, 0x18 bytes: 0x735770 for a sphere, 0x735DB0
// a capsule, ...; its handle at +8 is the library body and the entry's index): what the .mtn
// shape's properties go through into the library's entry (0x7A7020 at the creation).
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
    void setTransform(const Gear::Mat4& matrix);

    // vt+0xA0 (0x736070 -> 0x87A5B0): a capsule's half length (mot::setCapsuleHalfLength)
    void setCapsuleHalfLength(f32 halfLength);

    // vt+0x98 (a sphere's 0x736070 -> 0x87A5B0, a box's 0x736590 -> 0x87A510): its radius / its half extents
    void setRadius(f32 radius);
    void setHalfExtents(Gear::Vec3 halfExtents);

    // vt+0x94 (0x736010 -> 0x87B020): a world point inside the shape (mot::Body::containsPoint)
    bool containsPoint(Gear::Vec3 point) const;

    // vt+0x34 (0x736040 -> 0x79FE10): the group's bit (0x87B1D0); with `fromTable` the group's
    // rules from the manager's table (0x735B60 -> 0x79FF60); then the ragdoll's swap for the body's
    // keyframed state (0x7A0320)
    void setGroup(u32 group, bool fromTable);

    // vt+0x38: the group (the highest bit of the entry's group, 0x87AB10)
    u32 group() const;

    // 0x7A0320: a shape in group 4 on a keyframed body goes to 5, one in 5 on a body that isn't
    // goes to 4, each with its table rules (docs/formats/motion.md 3)
    void swapRagdollGroup(bool keyframed);
    void setRules(u64 rules);       // vt+0x40 (0x79FF60 -> 0x87B6B0)
    void setLocalGroup(u32 group);  // vt+0x48 (0x79FEB0 -> 0x87B390: the bit 1 << group)
    void setLocalRules(u32 rules);  // vt+0x50 (0x79FF10 -> 0x87B430)
    void setQueryFlags(u64 flags);  // vt+0x58 (0x7A0180 -> 0x87B640)

    // vt+0x68 (0x79FFB0 -> 0x87B290): the entry's collision detection. Switching it on also makes the
    // body ignore what it overlaps (0x726080, PhysicsBody::ignoreOverlappedBodies)
    void setDetects(bool on);

    // vt+0x6C (0x736CD0 -> 0x87AFF0): the entry collides and detects (its bits 0x2 and 0x4)
    bool detects() const;
    void setReports(bool on);  // vt+0x60 (0x7A01E0 -> 0x87B2C0)
    void setFlag10(bool on);   // vt+0x70 (0x7A0040 -> 0x87B330)

private:
    PhysicsBody& body_;
    u32 entry_;
    const Shape* data_;
};

// The engine's joint wrapper (0x72AB70, 0x24 bytes, vtable 0xCA2198; docs/formats/motion.md 4.6):
// the library joint it was made with, its base (+8) and attached (+0xC) body wrappers, and the
// motor's state the engine keeps beside the library's: a spherical joint's motor switch (+0x14)
// and strength (+0x18), a hinge's motor mode (+0x1C) and strength (+0x20). The strength s in
// [0, 1] becomes the library's maximum impulse rate 10^(6·s) − 1 (0x72AC60); a strength of 0
// turns the motor off (0x72B900, 0x72B970).
class Joint final : public physics::Joint {
public:
    Joint(LyN::MotionLibrary::Constraint& library, PhysicsBody& base, PhysicsBody& attached)
        : library_(&library), base_(&base), attached_(&attached) {}

    // 0x72AC10: nothing of the library's joint released
    ~Joint() = default;

    // 0x87C2D0 / 0x87C4B0 / 0x87C3A0: the library joint of the base and attached bodies, in the
    // entity when they're of one (0x8E4420), else in the world (0x890D00)
    static LyN::MotionLibrary::Constraint& addLibrary(PhysicsBody& base, PhysicsBody& attached,
                                                      std::unique_ptr<LyN::MotionLibrary::Constraint> libraryJoint);

    // 0x72B1E0: a point-to-point joint (the library's, 0x87C3A0, its name a debug name) from `base`
    // at `anchorBase` to `attached` at `anchorAttached`; `attached`'s parent joint when both are of
    // one entity
    static std::unique_ptr<Joint> pointToPoint(PhysicsBody& base, PhysicsBody& attached, Gear::Vec3 anchorBase,
                                               Gear::Vec3 anchorAttached);

    LyN::MotionLibrary::Constraint& library() { return *library_; }
    PhysicsBody& base() const { return *base_; }
    PhysicsBody& attached() const { return *attached_; }
    MtnConstraint* link = nullptr;  // +4: the engine constraint that made it

    // vt+4 (0x72B5A0 -> 0x87C1E0): the library joint's kind (3 hinge, 5 spherical, 1 point-to-point)
    u32 kind() const;

    // vt+0x10 / +0x14 (0x72B5C0, 0x72B8D0): a spherical joint's motor switch (then 0x72B970 and the
    // constraint's info +0x60, 0x72BA10)
    bool sphericalMotor() const { return sphericalMotor_; }
    void setSphericalMotor(bool on);

    // vt+0x18 (0x72B840): a spherical joint's motor target (the relative rotation, 0x79F8A0), when
    // its motor is on (0x87C800, then a wake of body A)
    void setSphericalTarget(const Gear::Mat4& matrix);

    // vt+0x1C / +0x20 (0x72B580, 0x72B6D0): a hinge's motor mode (then 0x72B900 and the info +0x5C,
    // 0x72B9D0)
    u32 hingeMode() const { return hingeMode_; }
    void setHingeMode(u32 mode);

    // vt+0x24 (0x72B680): a hinge's motor target, when its mode isn't 0 (0x87C670, a wake of A)
    void setHingeTarget(f32 target);

    // 0x72B5E0 / 0x72B790 (through 0x7297B0): the motor's strength: the library's gain, then the
    // motor applied, the strength kept in the constraint's info (+0x68 / +0x8C)
    void setStrength(f32 strength);

    // Set at the creation (0x72B030, 0x72B2C0)
    bool sphericalMotor_ = false;  // +0x14
    f32 sphericalStrength_ = 0;    // +0x18
    u32 hingeMode_ = 0;            // +0x1C
    f32 hingeStrength_ = 0;        // +0x20

    void applyHingeMotor();      // 0x72B900
    void applySphericalMotor();  // 0x72B970

private:
    LyN::MotionLibrary::Constraint* library_;  // +0x10
    PhysicsBody* base_;                        // +8
    PhysicsBody* attached_;                    // +0xC
};

// 0x72AC60: 10^(6·clamp(s, 0, 1)) − 1 (__libm_sse2_powf)
f32 motorGain(f32 strength);

}  // namespace LyN::Motion
