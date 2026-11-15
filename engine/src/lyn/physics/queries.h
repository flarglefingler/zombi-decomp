#pragma once

#include <map>
#include <memory>
#include <vector>

#include "abi/physics.h"

namespace motion {
class Modifier;
class PhysicsBody;
}  // namespace motion
namespace obj {
class GameObject;
}
namespace wor {
class Objects;
}

// The engine's physics::Interface (abi/physics.h; the exe's object 0x63FB60): the queries the
// gamecode makes of the physics library. Its rays (vt+0x84), sphere sweeps (vt+0x8C) and capsule
// sweeps (vt+0x94) are the library's casts on MOTION's world (mot/queries/world_query.h,
// docs/formats/motion_library.md 9), queued in their context and run when the context's queries
// are run (vt+0xFC), as in the exe; each library hit becomes the engine's (0x7348A0).
namespace physics {

class Queries final : public Interface {
public:
    Queries();
    ~Queries();

    // The engine's world: the level objects a hit on the level's MOTION components gives (null:
    // none)
    void setObjects(wor::Objects* objects) { objects_ = objects; }

    zd_World* zd_WorldGet(i32 index) override;

    // vt+0x2C (0x645300): a run-time MOTION component's entity (motion::PhysicsEntity) when the
    // manager made it; without one (no manager: the tools that don't run MOTION), [I] its bodies,
    // a bone-linked one at its bone as the capsule sweep sees it, the others at the object, with
    // no collision to switch (docs/deviations.md T37); none for another modifier
    zd_Entity* zd_EntityGet(zd_MDF* motion) override;

    // vt+0x5C / +0x70: a point-to-point joint between two MOTION bodies (motion::Joint), its release
    zd_Joint* zd_PointToPointCreate(const char* name, zd_Body* a, zd_Body* b, const core::Vec3* anchorA,
                                    const core::Vec3* anchorB) override;
    void zd_JointRelease(zd_Joint* joint) override;
    zd_Result* zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits, zd_QueryParams* params) override;
    zd_Result* zd_CastSphereSweepWorld(i32 context, zd_World* world, zd_SphereSweep* sweep, i32 maxHits,
                                       zd_QueryParams* params) override;
    zd_Result* zd_CastCapsuleSweepWorld(i32 context, zd_World* world, zd_CapsuleSweep* sweep, i32 maxHits,
                                        zd_QueryParams* params) override;
    zd_Result* zd_OverlapSphereWorld(i32 context, zd_World* world, zd_Sphere* sphere, i32 maxHits,
                                     zd_QueryParams* params) override;
    zd_Sphere* zd_SphereNew() override;
    void zd_SphereRelease(zd_Sphere* sphere) override;

    // vt+0xB4 (0x732F30) / vt+0xB0 (0x732DB0): a box against a world / against some bodies, like the
    // sphere's (the library's box overlaps, mot/queries/world_overlaps.cpp); vt+0xEC / +0xF0 the box
    zd_Result* zd_OverlapBoxWorld(i32 context, zd_World* world, zd_Box* box, i32 maxHits,
                                  zd_QueryParams* params) override;
    zd_Result* zd_OverlapBoxBodies(i32 context, zd_Body* const* bodies, u32 bodyCount, zd_Box* box, i32 maxHits,
                                   zd_QueryParams* params) override;
    zd_Box* zd_BoxNew() override;
    void zd_BoxRelease(zd_Box* box) override;
    void zd_ResultRelease(zd_Result* result) override;
    zd_Ray* zd_RayNew() override;
    void zd_RayRelease(zd_Ray* ray) override;
    zd_SphereSweep* zd_SphereSweepNew() override;
    void zd_SphereSweepRelease(zd_SphereSweep* sweep) override;
    zd_CapsuleSweep* zd_CapsuleSweepNew() override;
    void zd_CapsuleSweepRelease(zd_CapsuleSweep* sweep) override;
    zd_QueryParams* zd_QueryParamsNew() override;
    void zd_QueryParamsRelease(zd_QueryParams* params) override;
    void zd_QueriesRun(i32 context) override;

    // vt+0x10C (0x645530): the MOTION manager's RagdollMaxCount (5); [I] 0 without one (the tools
    // that don't run MOTION, whose stand-in entities can't take a ragdoll: the gamecode then takes
    // its paths without one, as a bare `RagdollMaxCount` option would give)
    u32 zd_RagdollMaxCountGet() const override;

    // vt+0x108 (0x643050): the ballistic solve
    bool zd_BallisticVelocityGet(f32 speed, core::Vec3 from, core::Vec3 to, f32 gravity,
                                 core::Vec3* out) const override;

    // The world's vt+0x2C, +0xC and +0x10: its gravity and the disabled pairs (motion::PhysicsWorld)
    void zd_WorldGravityGet(zd_World* world, core::Vec3* out) override;
    void zd_WorldCollisionsOff(zd_World* world, zd_Entity* a, zd_Entity* b, bool flag) override;
    void zd_WorldBodyCollisionsOff(zd_World* world, zd_Body* a, zd_Entity* b, bool flag) override;

private:
    struct Ray;
    struct Sweep;
    struct Sphere;
    struct Box;
    struct Capsule;
    struct Params;
    struct Hit;
    struct Result;
    struct Cast;
    struct Body;
    struct Entity;
    std::map<const motion::Modifier*, std::unique_ptr<Entity>> entities_;

    // A cast's hits: the library's ray, sphere or capsule sweep against the world's bodies
    // (mot/queries/world_query.h), nearest first, at most maxHits
    void libraryCast(const Cast& c);

    // A library hit on `body`'s shape entry `entry` (at `triangle`) into the engine's (0x7348A0):
    // its body, surface, game material, object, body kind and part
    void libraryHitSet(Hit& h, motion::PhysicsBody& body, u32 entry, u32 triangle);

    // [I] The object a hit on a level MOTION component the engine's world doesn't run gives
    // (vt+0x14, its modifier's +0x20): the level object the world runs when there's one, else a
    // stand-in of it (its key and the scene's transform, no components), made once, which nothing
    // applies or draws (docs/deviations.md T22)
    zd_OBJ* levelObjectOf(const motion::Modifier& m);
    std::map<u32, std::unique_ptr<obj::GameObject>> levelObjectsByKey_;
    wor::Objects* objects_ = nullptr;
    std::vector<Cast> queued_;
};

}  // namespace physics
