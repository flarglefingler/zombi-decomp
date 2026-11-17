#pragma once

#include <map>
#include <memory>
#include <vector>

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"

// The engine's physics::Interface (Abi/Physics.h; the exe's object 0x63FB60) as the gamecode calls it, and the ray
// helpers the extraction's capsule contacts use.
//   Queries         the interface's queries: rays (vt+0x84), sphere sweeps (vt+0x8C), capsule sweeps (vt+0x94) and the
//                   sphere / box overlaps, queued in their context and run when the context's queries run (vt+0xFC)
//                   by the MOTION library on MOTION's world; the MOTION entities and bodies, joints, the ragdoll cap,
//                   the ballistic solve and the worlds' gravity and disabled pairs.
//   CapsuleContact, segmentSegment, raySegment   the ray against a body's spheres and capsules [I].
// Was: Queries.h / Queries.cpp (the physics::Interface queries: rays, sphere and capsule sweeps), CapsuleCast.h /
// CapsuleCast.cpp (the capsule-cast helper, CapsuleContact etc.).
// Docs: docs/formats/physics.md (the engine's queries), docs/formats/motion_library.md 9 (the library's casts),
// docs/deviations.md T22 and T37.

namespace LyN::Physics {
class Queries;
}

namespace LyN::Motion {
class Modifier;
class PhysicsBody;
}  // namespace LyN::Motion

namespace LyN::Objects {
class GameObject;
}

namespace LyN::World {
class Objects;
}

namespace LyN::Physics {

// The engine's physics::Interface (Abi/Physics.h; the exe's object 0x63FB60): the queries the
// gamecode makes of the physics library. Its rays (vt+0x84), sphere sweeps (vt+0x8C) and capsule
// sweeps (vt+0x94) are the library's casts on MOTION's world (MotionLibrary/Queries/WorldQuery.h,
// docs/formats/motion_library.md 9), queued in their context and run when the context's queries
// are run (vt+0xFC), as in the exe; each library hit becomes the engine's (0x7348A0).
class Queries final : public ::physics::Interface {
public:
    Queries();
    ~Queries();

    // The engine's world: the level objects a hit on the level's MOTION components gives (null:
    // none)
    void setObjects(LyN::World::Objects* objects) { objects_ = objects; }

    ::physics::World* worldGet(i32 index) override;

    // vt+0x2C (0x645300): a run-time MOTION component's entity (motion::PhysicsEntity) when the
    // manager made it; without one (no manager: the tools that don't run MOTION), [I] its bodies,
    // a bone-linked one at its bone as the capsule sweep sees it, the others at the object, with
    // no collision to switch (docs/deviations.md T37); none for another modifier
    ::physics::Entity* entityGet(MDF* motionHandle) override;

    // vt+0x5C / +0x70: a point-to-point joint between two MOTION bodies (motion::Joint), its release
    ::physics::Joint* pointToPointCreate(const char* name, ::physics::Body* bodyA, ::physics::Body* bodyB,
                                         const Gear::Vec3* anchorA, const Gear::Vec3* anchorB) override;
    void jointRelease(::physics::Joint* joint) override;
    ::physics::Result* castRayWorld(i32 context, ::physics::World* world, ::physics::Ray* ray, i32 maxHits,
                                    ::physics::QueryParams* params) override;
    ::physics::Result* castSphereSweepWorld(i32 context, ::physics::World* world, ::physics::SphereSweep* sweep,
                                            i32 maxHits, ::physics::QueryParams* params) override;
    ::physics::Result* castCapsuleSweepWorld(i32 context, ::physics::World* world, ::physics::CapsuleSweep* sweep,
                                             i32 maxHits, ::physics::QueryParams* params) override;
    ::physics::Result* overlapSphereWorld(i32 context, ::physics::World* world, ::physics::Sphere* sphere, i32 maxHits,
                                          ::physics::QueryParams* params) override;
    ::physics::Sphere* sphereNew() override;
    void sphereRelease(::physics::Sphere* sphere) override;

    // vt+0xB4 (0x732F30) / vt+0xB0 (0x732DB0): a box against a world / against some bodies, like the
    // sphere's (the library's box overlaps, MotionLibrary/Queries/WorldQuery.cpp); vt+0xEC / +0xF0 the box
    ::physics::Result* overlapBoxWorld(i32 context, ::physics::World* world, ::physics::Box* box, i32 maxHits,
                                       ::physics::QueryParams* params) override;
    ::physics::Result* overlapBoxBodies(i32 context, ::physics::Body* const* bodies, u32 bodyCount, ::physics::Box* box,
                                        i32 maxHits, ::physics::QueryParams* params) override;
    ::physics::Box* boxNew() override;
    void boxRelease(::physics::Box* box) override;
    void resultRelease(::physics::Result* result) override;
    ::physics::Ray* rayNew() override;
    void rayRelease(::physics::Ray* ray) override;
    ::physics::SphereSweep* sphereSweepNew() override;
    void sphereSweepRelease(::physics::SphereSweep* sweep) override;
    ::physics::CapsuleSweep* capsuleSweepNew() override;
    void capsuleSweepRelease(::physics::CapsuleSweep* sweep) override;
    ::physics::QueryParams* queryParamsNew() override;
    void queryParamsRelease(::physics::QueryParams* params) override;
    void queriesRun(i32 context) override;

    // vt+0x10C (0x645530): the MOTION manager's RagdollMaxCount (5); [I] 0 without one (the tools
    // that don't run MOTION, whose stand-in entities can't take a ragdoll: the gamecode then takes
    // its paths without one, as a bare `RagdollMaxCount` option would give)
    u32 ragdollMaxCountGet() const override;

    // vt+0x108 (0x643050): the ballistic solve
    bool ballisticVelocityGet(f32 speed, Gear::Vec3 from, Gear::Vec3 to, f32 gravity, Gear::Vec3* out) const override;

    // The world's vt+0x2C, +0xC and +0x10: its gravity and the disabled pairs (motion::PhysicsWorld)
    void worldGravityGet(::physics::World* world, Gear::Vec3* out) override;
    void worldCollisionsOff(::physics::World* world, ::physics::Entity* entityA, ::physics::Entity* entityB,
                            bool flag) override;
    void worldBodyCollisionsOff(::physics::World* world, ::physics::Body* bodyA, ::physics::Entity* entityB,
                                bool flag) override;

private:
    struct RayImplementation;
    struct Sweep;
    struct SphereImplementation;
    struct BoxImplementation;
    struct Capsule;
    struct Params;
    struct Hit;
    struct ResultImplementation;
    struct Cast;
    struct BodyImplementation;
    struct EntityImplementation;
    std::map<const LyN::Motion::Modifier*, std::unique_ptr<EntityImplementation>> entities_;

    // A cast's hits: the library's ray, sphere or capsule sweep against the world's bodies
    // (MotionLibrary/Queries/WorldQuery.h), nearest first, at most maxHits
    void libraryCast(const Cast& queuedCast);

    // A library hit on `body`'s shape entry `entry` (at `triangle`) into the engine's (0x7348A0):
    // its body, surface, game material, object, body kind and part
    void libraryHitSet(Hit& hit, LyN::Motion::PhysicsBody& body, u32 entry, u32 triangle);

    // [I] The object a hit on a level MOTION component the engine's world doesn't run gives
    // (vt+0x14, its modifier's +0x20): the level object the world runs when there's one, else a
    // stand-in of it (its key and the scene's transform, no components), made once, which nothing
    // applies or draws (docs/deviations.md T22)
    OBJ* levelObjectOf(const LyN::Motion::Modifier& modifier);
    std::map<u32, std::unique_ptr<LyN::Objects::GameObject>> levelObjectsByKey_;
    LyN::World::Objects* objects_ = nullptr;
    std::vector<Cast> queued_;
};

// [I] The extraction's ray against a body's spheres and capsules (Motion/PhysicsEntity.cpp: the
// library's ray against an entity, physics::Interface vt+0x80 with the flags' 0x2, the hits from
// inside and the exits, isn't transcribed; the queries' casts are the library's,
// MotionLibrary/Queries/WorldQuery.h). Distances in float.
struct CapsuleContact {
    f32 time = 0;          // along the ray, 0..1
    Gear::Vec3 onCapsule;  // the ray's point at that time
    Gear::Vec3 onTarget;   // the closest point of the target's segment (a point for a sphere)
};

// The closest points of segments p0p1 and q0q1; their distance. (p0, p1 are firstStart, firstEnd; q0, q1 are
// secondStart, secondEnd; cp and cq are the closest points on the first and the second.)
f32 segmentSegment(Gear::Vec3 firstStart, Gear::Vec3 firstEnd, Gear::Vec3 secondStart, Gear::Vec3 secondEnd,
                   Gear::Vec3& closestOnFirst, Gear::Vec3& closestOnSecond);

// A ray against a capsule or sphere (the segment q0q1 within `reach`; a point when q0 == q1): its
// first contact (0..1), solved exactly (the cylinder, then the end spheres); a ray that starts
// inside doesn't hit it. onCapsule is the ray's point at that time, onTarget the segment's closest
// point to it. (q0, q1 are segmentStart, segmentEnd.)
bool raySegment(Gear::Vec3 origin, Gear::Vec3 delta, Gear::Vec3 segmentStart, Gear::Vec3 segmentEnd, f32 reach,
                CapsuleContact& out);

}  // namespace LyN::Physics
