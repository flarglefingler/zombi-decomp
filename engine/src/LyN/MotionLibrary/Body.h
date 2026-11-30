#pragma once

#include <memory>
#include <vector>
#include <string>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// Body (header): a body of MOTION's library and the records it hands to the engine.
//   ShapeEntry      one shape on a body (its local transform, filters, mass and flags)
//   Proxy           the broadphase proxy a body carries (box, filters, kind, state flags)
//   Body            a library body: transform, shape entries, flags, and the lists of its contacts, overlaps, joints
//   BodyContact     one contact point as the library reports it to the engine (bodyContacts)
//   BodyOverlap     one overlap of a zone as the library lists it (bodyOverlaps)
//   Material        a library material (friction, restitution, the pair filter materialsMeet)
// Specs: docs/formats/motion_library.md 3, 8.1, 8.5; docs/formats/motion.md 4.7, 4.8.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Was: body.h                        ShapeEntry, Proxy, Body
//   Was: body_contacts.h               BodyContact
//   Was: body_overlaps.h               BodyOverlap
//   Was: material.h                    Material

namespace LyN::MotionLibrary {

class Entity;
struct Constraint;
class Island;
class Shape;
class World;
struct ContactRecord;
struct OverlapRecord;
class Body;

// A shape on a body (0x8E56D0's entry, 0x30 bytes)
struct ShapeEntry {
    std::unique_ptr<Shape> shape;      // +0
    std::unique_ptr<Transform> local;  // +4 (null: the identity, 0xDB5A80; set when the shape's
                                       // matrix differs from it by more than 1e−6 in any term)
    u64 queryFlags = ~0ull;            // +8
    u64 group = ~0ull;                 // +0x10: the group's bit (1 << g)
    u64 rules = ~0ull;                 // +0x18
    u32 localGroup = ~0u;              // +0x20: the local group's bit
    u32 localRules = ~0u;              // +0x24
    f32 mass = 0;                      // +0x28: its volume × its density (1000 by default)

    // +0x2C: 0x1 volumetric (has mass), 0x2 collidable (cleared for a mesh on a dynamic body that
    // isn't keyframed), 0x4 detects collision, 0x8 reports contacts, 0x10 the .mtn shape flag 0x4
    enum : u8 { Volumetric = 0x1, Collidable = 0x2, Detects = 0x4, Reports = 0x8, Flag10 = 0x10 };
    u8 flags = 0;

    Transform transformIn(const Transform& bodyTransform) const;  // the shape's frame in the world
};

// The broadphase proxy (0x877EE0, 0x50 bytes)
struct Proxy {
    // +0: the broadphase tree's item of this proxy (0: none; 0xFFFFFFFF after it left the tree)
    u32 treeItem = 0;

    // The box a fresh proxy covers: everything (the largest finite f32 each way)
    static constexpr f32 kUnboundedExtent = 3.4028235e38f;

    // Bit 15 of the kind: a movable (rigid) body (kind 0x8002), clear on a static one (kind 1)
    static constexpr u16 kMovableBit = 0x8000;

    // The low bits of the state byte that hold the sleep state (+0x4B & 0xF)
    static constexpr u8 kSleepStateMask = 0xF;

    Aabb aabb{{-kUnboundedExtent, -kUnboundedExtent, -kUnboundedExtent},
              {kUnboundedExtent, kUnboundedExtent, kUnboundedExtent}};  // +4
    u32 movedStep = 0;  // +0x1C: the step a static body last moved at
    Entity* entity = nullptr;  // +0x20

    // +0x28 ... +0x44: the ORs of its shapes' query flags, groups, rules, local groups and rules
    u64 queryFlags = 0;
    u64 group = 0;
    u64 rules = 0;
    u32 localGroup = 0;
    u32 localRules = 0;

    // +0x48: 1 static, 0x8002 rigid (bit 15: movable)
    u16 kind = 0;

    // +0x4A: 0x1 disabled, 0x2 no shape detects collision, 0x4 phantom, 0x8 keyframed, 0x10 local only
    enum : u8 { Disabled = 0x1, NoDetection = 0x2, Phantom = 0x4, Keyframed = 0x8, LocalOnly = 0x10 };
    u8 flags = 0;

    // +0x4B & 0xF: 0 awake, 1 ready to sleep, 2 asleep
    u8 state = 0;
    u32 serial = 0;  // +0x4C: DAT_00D427C0, counted at each proxy's creation
    bool movable() const { return kind & kMovableBit; }
};

// A library body (base 0x877E10, vtable 0xCB22A0; docs/formats/motion_library.md 8.1): its
// broadphase proxy (+0x1C), its transform (+0x20..+0x5C), its shape entries (+0x78, 0x30 bytes
// each, u16 count at +0x7C) and its flags (+0x6C, +0x6E). A static body (0x878D90) is one of these
// with kind 1; a rigid body (0x87EB50, MotionLibrary/RigidBody.h) adds the mass and the velocities.
class Body {
public:
    enum Kind : u16 { kStatic = 1, kRigid = 0x8002 };
    explicit Body(Kind bodyKind);
    virtual ~Body();

    // The proxies' serials (DAT_00D427C0) count the order the proxies are made in. A level's objects make theirs as the
    // engine loads them, not in the order the exe's world load runs their modifiers' AfterLoading (0x6A2C40 ->
    // 0x6A2E80 -> 0x6E9510 -> 0x7C8150: the objects of the world's array, in that order), so a block of serials is
    // reserved for each object in that order (the first of `count` serials, the counter moved past them), and the
    // object's bodies take theirs from its block (the next body made takes `serial`).
    static u32 serialBlockReserve(u32 count);
    static void serialForNext(u32 serial);
    Body(const Body&) = delete;
    Body& operator=(const Body&) = delete;

    Kind kind() const { return Kind(proxy.kind); }
    bool isStatic() const { return !proxy.movable(); }

    // 0x878B10: not disabled (proxy +0x4A & 1)
    bool enabled() const { return !(proxy.flags & Proxy::Disabled); }
    bool keyframed() const { return proxy.flags & Proxy::Keyframed; }

    // vt+0x50 (0x8E56D0; a rigid body's 0x87ED80 then its mass): a shape at `local` in the body;
    // returns its index
    virtual u32 addShape(std::unique_ptr<Shape> shape, const Transform& local);

    // vt+0x48 (0x8E6C00): the transform, then the AABB (vt+0x38) and the world's notice
    virtual void setTransform(const Transform& newTransform);

    // vt+0x58 (0x8784F0; a rigid body's 0x87F620 then its mass properties): an entry's local
    // transform (none when it's within 1e−6 of the identity in every term), then with `update` the
    // box and the world's notice (0x8E68A0(0))
    virtual void setShapeTransform(u32 entry, const Transform& local, bool update);

    // 0x8E68A0(0): the box (vt+0x38), then the listeners' event 0 when its entity is in a world
    void changed();

    // vt+0x38 (0x8E6D60): the proxy's box, the union of its shapes' (the first entry's alone
    // when it has one shape)
    void updateAabb();

    // vt+0x44 (0x8E6BA0 -> 0x8E54B0): the keyframed flag (proxy +0x4A bit 3), every entry
    // collidable when it's set or the shape is volumetric
    virtual void setKeyframed(bool on);

    // vt+0x2C (0x878440): the disabled flag (proxy +0x4A bit 0), the world told (0x8782E0: event
    // 6 enabled, 7 disabled); 0x878BF0 also zeroes a rigid body's velocities when it's disabled
    void setEnabled(bool on);

    // 0x878B90: the can-sleep switch (+0x6E bit 1 when it can't)
    void setCanSleep(bool on);
    bool canSleep() const { return !(flags6E & NeverSleeps); }

    // 0x878C60: +0x6E bit 3, the gravity ignored
    void setGravityDisabled(bool on) {
        if (bool(flags6E & IgnoresGravity) != on) flags6E ^= IgnoresGravity;
    }

    bool gravityDisabled() const { return flags6E & IgnoresGravity; }

    // The ORs of the entries' filters into the proxy, the detection flag and +0x6E bit 0 (the tail
    // of 0x8E56D0, which every entry setter repeats)
    void updateFilter();

    // 0x8794B0: the body's +0x6C bit 0 (a shape entry with the flag 0x10, the .mtn shape flag 0x4:
    // the CCD pass casts it) kept to the entries: set (with the listeners' event 4) when one has it,
    // cleared (event 5) when none does. In a world the body enters or leaves its CCD set
    void updateCcd();
    bool ccd() const { return ccd_; }

    // 0x87B020 (the engine's shape wrapper vt+0x94 reaches it): whether the world point lies in entry `entry`'s
    // shape: through the body's frame, then the entry's local one (the identity without one), lane by lane
    // ((p.x·X + p.y·Y) + p.z·Z with the axes as rows, the op order of the library's SSE), then the shape's
    // vt+0x2C
    bool containsPoint(u32 entry, Vec3 point) const;

    const Transform& transform() const { return transform_; }
    std::vector<ShapeEntry>& entries() { return entries_; }
    const std::vector<ShapeEntry>& entries() const { return entries_; }
    Entity* entity() const { return proxy.entity; }

    // The world its entity is in (entity +0x10), null when none
    World* world() const;

    Proxy proxy;  // +0x1C
    u32 indexInEntity = 0;  // +0xC

    // +0x6E: 0x1 no shape reports contacts, 0x2 never sleeps, 0x8 ignores gravity, 0x10 the mass
    // properties wait (set while keyframed, 0x87ED80), 0x40 the .mtn body flag 0x1000
    enum : u8 { NoReports = 0x1, NeverSleeps = 0x2, IgnoresGravity = 0x8, MassPending = 0x10, Flag40 = 0x40 };
    u8 flags6E = 0;

    // +0x18: a rigid body's still timer (0x8ED270)
    f32 sleepTimer = 0;

    // The island it's in (+8) and its index there (+0x10, 0xFFFF none; MotionLibrary/Solver/Islands.h)
    Island* island = nullptr;
    static constexpr u16 kNoIslandSlot = 0xFFFF;  // islandSlot's value for a body in no island
    u16 islandSlot = kNoIslandSlot;

    // +0x60: the narrowphase's records of its contacts, in the order they were made (0x903250)
    std::vector<ContactRecord*> records;

    // +0x64: its overlap records (a zone's pairs), as a list from the ring's head (MotionLibrary/Collision/
    // Overlaps.h: linkOverlap, unlinkOverlap)
    std::vector<OverlapRecord*> overlaps;

    // +0x68: the joints it's in, in the order they were linked (0x903250(2); a joint to the world
    // isn't linked)
    std::vector<Constraint*> constraints;
    void* userData = nullptr;  // the engine's body wrapper (+0x14 in the exe)

    // The rigid body's vt+0x14 (0x8EBB80) / +0x10 (0x8EC160): awake (the state's low bits and the
    // still timer cleared) / asleep (state 2, the velocities zeroed, its contacts' manifolds freed).
    // A static body has neither.
    virtual void activate() {}
    virtual void deactivate() {}

    // vt+8 (0x8EC3F0) / vt+0xC (0x8ED270): the position integration and the still timer
    virtual void integrate(f32 timeStep) { (void)timeStep; }

    virtual void updateSleepTimer(f32 timeStep, f32 duration, f32 linearThreshold, f32 angularThreshold) {
        (void)timeStep;
        (void)duration;
        (void)linearThreshold;
        (void)angularThreshold;
    }

    // 0x891AA0's mass step: a rigid body that stopped being keyframed gets its centre of mass and
    // inertia (0x8EC9A0, 0x8ECB10), its +0x6E flag 0x10 cleared (set while it's keyframed)
    virtual void keyframedMassProperties() {}

    // The proxy's state +0x4B & 0xF: 0 awake, 1 ready to sleep, 2 asleep
    u8 sleepState() const { return proxy.state & Proxy::kSleepStateMask; }

protected:
    Transform transform_;  // +0x20
    std::vector<ShapeEntry> entries_;
    bool ccd_ = false;  // +0x6C bit 0
};

// A body's contact points as the library reports them (0x8789D0 -> 0x8E7160, 0x108 bytes each,
// 0x8E71F0; docs/formats/motion_library.md 3): every point of every manifold of every record the
// body is in, from the body's side (the parts of a record where it's B swapped, the normal
// negated), which the engine gathers each substep for the bodies with contact reports
// (docs/formats/motion.md 4.7).
struct BodyContact {
    Body* body = nullptr;  // [0]: the body asked about
    Body* other = nullptr;  // [1]
    u16 shape = 0, otherShape = 0;  // [3], [5]: their shape entries
    Vec3 local, otherLocal;  // [8..10], [0xB..0xD]: the points in their bodies' frames
    Vec3 normal;  // [0xE..0x10]: from the body toward the other
    Vec3 point, otherPoint;  // [0x17..0x19], [0x1A..0x1C]: the points in the world
    f32 separation = 0;  // [0x1D]
};

// 0x8E7160: the body's records in its list's order (+0x60, the order they were made), each
// manifold, each point (+0x110 of them), appended to `out`; the number appended. Each world point
// ((r1·l.y + r0·l.x) + r2·l.z) + t in its body's frame. [I] Not mirrored: the triangles' ids
// ([6], [7]), the points' velocities (0x8E7AA0, [0x11..0x16]) and the material parts of a body
// with +0x6E bit 7 ([0x1E..]): nothing the engine runs reads them
u32 bodyContacts(const Body& body, std::vector<BodyContact>& out);

// A body's overlaps as the library lists them (0x878AB0 -> 0x8E5030 -> 0x9039A0, 0x10 bytes each;
// docs/formats/motion_library.md 8.5): one per overlap record in its ring, from the head, which
// the engine gathers each substep for its zones (docs/formats/motion.md 4.8).
struct BodyOverlap {
    Body* body = nullptr;  // +0: the body asked about
    Body* other = nullptr;  // +4: the record's other body
    u32 state = 0;  // +8: the record's (OverlapRecord::State)
    u32 pairs = 0;  // +0xC: its shape pairs' count
};

// 0x8E5030: the body's records from its ring's head appended to `out`; the number appended. (The
// exe writes at most what the caller's buffer holds and returns the full count; the engine then
// grows its buffer and asks again, 0x799DB0, so it gets these entries.)
u32 bodyOverlaps(const Body& body, std::vector<BodyOverlap>& out);

// A library material (0x87BB20, 0x40 bytes; docs/formats/motion_library.md 8.1): friction (+0x18),
// the queries' flags (+0x1C), restitution (+0x20), and a group, rules and a third mask (+0x28,
// +0x30, +0x38), all −1 as the constructor leaves them and nothing the engine reads sets them
// (so the materials' own pair filter, below, always passes in the data). The engine makes the
// .gml's materials through physics::Interface vt+0x78 (0x72BAC0 -> 0x87BD10); a shape without one
// has the library's "Default material" (0x8797C0 -> 0x8E8DD0: friction 0.25, every query flag,
// restitution 0).
struct Material {
    std::string name;

    // 0x8E8DD0: the default material's friction, and the constructor's
    static constexpr f32 kDefaultFriction = 0.25f;

    f32 friction = kDefaultFriction;  // +0x18
    u32 queriesFlags = ~0u;  // +0x1C
    f32 restitution = 0;  // +0x20
    u64 group = ~0ull;  // +0x28
    u64 rules = ~0ull;  // +0x30

    // 0x8E8DD0: the shared default
    static const Material& defaultMaterial() {
        static const Material material{"Default material", kDefaultFriction, ~0u, 0.0f};

        return material;
    }
};

// The materials' own pair filter of the contact queries (0x8E1020's second test, the mesh routines'
// per-triangle test in 0x8C1A00, 0x8C1E70, 0x8C22E0): the pair meets when the target's rules share a
// bit with the cast shape's group or the cast shape's rules with the target's group
inline bool materialsMeet(const Material& cast, const Material& target) {
    return ((target.rules & cast.group) | (cast.rules & target.group)) != 0;
}

}  // namespace LyN::MotionLibrary
