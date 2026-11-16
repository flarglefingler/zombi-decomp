#pragma once

#include <map>
#include <memory>
#include <vector>

#include "Abi/Physics.h"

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

// The engine's physics::Interface (Abi/Physics.h; the exe's object 0x63FB60): the queries the
// gamecode makes of the physics library. Its rays (vt+0x84), sphere sweeps (vt+0x8C) and capsule
// sweeps (vt+0x94) are the library's casts on MOTION's world (MotionLibrary/Queries/world_query.h,
// docs/formats/motion_library.md 9), queued in their context and run when the context's queries
// are run (vt+0xFC), as in the exe; each library hit becomes the engine's (0x7348A0).
namespace physics {

class Queries final : public Interface {
public:
    Queries();
    ~Queries();

    // The engine's world: the level objects a hit on the level's MOTION components gives (null:
    // none)
    void setObjects(LyN::World::Objects* objects) { objects_ = objects; }

    World* worldGet(i32 index) override;

    // vt+0x2C (0x645300): a run-time MOTION component's entity (motion::PhysicsEntity) when the
    // manager made it; without one (no manager: the tools that don't run MOTION), [I] its bodies,
    // a bone-linked one at its bone as the capsule sweep sees it, the others at the object, with
    // no collision to switch (docs/deviations.md T37); none for another modifier
    Entity* entityGet(MDF* motion) override;

    // vt+0x5C / +0x70: a point-to-point joint between two MOTION bodies (motion::Joint), its release
    Joint* pointToPointCreate(const char* name, Body* a, Body* b, const Gear::Vec3* anchorA,
                              const Gear::Vec3* anchorB) override;
    void jointRelease(Joint* joint) override;
    Result* castRayWorld(i32 context, World* world, Ray* ray, i32 maxHits, QueryParams* params) override;
    Result* castSphereSweepWorld(i32 context, World* world, SphereSweep* sweep, i32 maxHits,
                                 QueryParams* params) override;
    Result* castCapsuleSweepWorld(i32 context, World* world, CapsuleSweep* sweep, i32 maxHits,
                                  QueryParams* params) override;
    Result* overlapSphereWorld(i32 context, World* world, Sphere* sphere, i32 maxHits, QueryParams* params) override;
    Sphere* sphereNew() override;
    void sphereRelease(Sphere* sphere) override;

    // vt+0xB4 (0x732F30) / vt+0xB0 (0x732DB0): a box against a world / against some bodies, like the
    // sphere's (the library's box overlaps, MotionLibrary/Queries/world_overlaps.cpp); vt+0xEC / +0xF0 the box
    Result* overlapBoxWorld(i32 context, World* world, Box* box, i32 maxHits, QueryParams* params) override;
    Result* overlapBoxBodies(i32 context, Body* const* bodies, u32 bodyCount, Box* box, i32 maxHits,
                             QueryParams* params) override;
    Box* boxNew() override;
    void boxRelease(Box* box) override;
    void resultRelease(Result* result) override;
    Ray* rayNew() override;
    void rayRelease(Ray* ray) override;
    SphereSweep* sphereSweepNew() override;
    void sphereSweepRelease(SphereSweep* sweep) override;
    CapsuleSweep* capsuleSweepNew() override;
    void capsuleSweepRelease(CapsuleSweep* sweep) override;
    QueryParams* queryParamsNew() override;
    void queryParamsRelease(QueryParams* params) override;
    void queriesRun(i32 context) override;

    // vt+0x10C (0x645530): the MOTION manager's RagdollMaxCount (5); [I] 0 without one (the tools
    // that don't run MOTION, whose stand-in entities can't take a ragdoll: the gamecode then takes
    // its paths without one, as a bare `RagdollMaxCount` option would give)
    u32 ragdollMaxCountGet() const override;

    // vt+0x108 (0x643050): the ballistic solve
    bool ballisticVelocityGet(f32 speed, Gear::Vec3 from, Gear::Vec3 to, f32 gravity, Gear::Vec3* out) const override;

    // The world's vt+0x2C, +0xC and +0x10: its gravity and the disabled pairs (motion::PhysicsWorld)
    void worldGravityGet(World* world, Gear::Vec3* out) override;
    void worldCollisionsOff(World* world, Entity* a, Entity* b, bool flag) override;
    void worldBodyCollisionsOff(World* world, Body* a, Entity* b, bool flag) override;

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
    // (MotionLibrary/Queries/world_query.h), nearest first, at most maxHits
    void libraryCast(const Cast& c);

    // A library hit on `body`'s shape entry `entry` (at `triangle`) into the engine's (0x7348A0):
    // its body, surface, game material, object, body kind and part
    void libraryHitSet(Hit& h, LyN::Motion::PhysicsBody& body, u32 entry, u32 triangle);

    // [I] The object a hit on a level MOTION component the engine's world doesn't run gives
    // (vt+0x14, its modifier's +0x20): the level object the world runs when there's one, else a
    // stand-in of it (its key and the scene's transform, no components), made once, which nothing
    // applies or draws (docs/deviations.md T22)
    OBJ* levelObjectOf(const LyN::Motion::Modifier& m);
    std::map<u32, std::unique_ptr<LyN::Objects::GameObject>> levelObjectsByKey_;
    LyN::World::Objects* objects_ = nullptr;
    std::vector<Cast> queued_;
};

}  // namespace physics
