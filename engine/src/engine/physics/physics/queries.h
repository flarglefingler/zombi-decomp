#pragma once

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include "abi/physics.h"

namespace cob {
class World;
struct Instance;
}
namespace motion {
class Modifier;
class PhysicsBody;
class World;
struct Shape;
}
namespace obj {
class GameObject;
}
namespace wor {
class Objects;
}

// The engine's physics::Interface (abi/physics.h; the exe's object 0x63FB60): the queries the
// gamecode makes of the physics library. [I] The library's queries aren't implemented
// (docs/formats/motion.md 11, package 7): world 0's rays hit a stand-in of its static mesh bodies
// (motion::World, every crossed triangle whose shape answers the mask) for the level objects it
// holds whole, and the collision objects the DYNs walk on for the others and for the level
// objects that move (cob::World::rayCastEach; docs/deviations.md T8); its sphere sweeps hit the
// collision objects (cob::World::sphereCast); a collision object's contact, a ray's or a capsule
// sweep's, reads its surface (vt+0xC) and game material (vt+0x10) from the static MOTION mesh
// bodies (T16, motionSurface): those the ray itself crosses, those at a sweep's contact. Its rays and capsule sweeps (the bullets' and the melee hit tests) also hit the run-time
// objects' bone-linked MOTION bodies (a zombie's ragdoll, motion/mtn/modifier.h) placed at their bones
// (physics/capsule_cast.h), several hits nearest first. Queries run when their context's queries
// are run (vt+0xFC), as in the exe.
namespace physics {

class Queries final : public Interface {
public:
    Queries();
    ~Queries();
    // What world 0's rays hit (null for nothing), and the MOTION bodies their hits' surfaces come
    // from (null: none, every surface 0).
    void setCollision(const cob::World* world) { collision_ = world; }
    void setMotion(const motion::World* world) { motion_ = world; }
    // The run-time objects whose MOTION bodies the rays and capsule sweeps hit (null: none); the
    // world a ray's level hits' stand-in objects belong to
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
    bool zd_BallisticVelocityGet(f32 speed, core::Vec3 from, core::Vec3 to, f32 gravity, core::Vec3* out) const override;
    // The world's vt+0x2C, +0xC and +0x10: its gravity and the disabled pairs (motion::PhysicsWorld)
    void zd_WorldGravityGet(zd_World* world, core::Vec3* out) override;
    void zd_WorldCollisionsOff(zd_World* world, zd_Entity* a, zd_Entity* b, bool flag) override;
    void zd_WorldBodyCollisionsOff(zd_World* world, zd_Body* a, zd_Entity* b, bool flag) override;

private:
    struct Ray;
    struct Sweep;
    struct Capsule;
    struct Params;
    struct Hit;
    struct Result;
    struct Cast;
    struct Body;
    struct Entity;
    std::map<const motion::Modifier*, std::unique_ptr<Entity>> entities_;
    // The capsule sweep's hits (each shape's first contact), nearest first, at most maxHits
    void capsuleCast(const Cast& c);
    // The ray's hits: the library's ray against the world's bodies (mot/queries/world_query.h),
    // nearest first, at most maxHits
    void rayCast(const Cast& c);
    // A library hit on `body`'s shape entry `entry` (at `triangle`) into the engine's (0x7348A0):
    // its body, surface, game material, object, body kind and part, shape
    void libraryHitSet(Hit& h, motion::PhysicsBody& body, u32 entry, u32 triangle);
    // Each capsule or sphere of the run-time objects' bone-linked MOTION bodies that answers the
    // cast's mask and whose object it doesn't ignore: its object, MOTION component index, body
    // index, shape index, the shape and its core segment in the world (q0 == q1 for a sphere)
    using BodyShapeFn = std::function<void(const obj::GameObject&, size_t, size_t, size_t, const motion::Shape&, core::Vec3,
                                           core::Vec3)>;
    void bodyShapesEach(const Cast& c, const BodyShapeFn& fn) const;
    // [I] A collision object's contact (T8) read on the physics world's static mesh it stands for:
    // the first MOTION mesh triangle (motion::World, T16) the probe `from` → `from + delta` crosses
    // (the cast's mask), whose surface's sound id (vt+0xC, 0x645540) and game material (vt+0x10,
    // 0x645280) the hit takes, 0 and 0 without one; its point when there's one. The one reading of
    // the rays' and the capsule sweeps' surfaces, each with its probe (docs/deviations.md T16,
    // T37 (1))
    bool motionSurface(Hit& h, core::Vec3 from, core::Vec3 delta, u64 mask, core::Vec3* point) const;
    // A body hit's object, kind, part, sound id and game material, and the shape it tells apart
    static void bodyHitSet(Hit& h, const obj::GameObject& o, size_t mi, size_t bi, size_t si, const motion::Shape& s);
    // [I] The object a ray's hit on a collision object gives (vt+0x14), standing in for the level
    // object whose MOTION body the library would hit: the run-time object the instance follows
    // (a door's), else a stand-in of the instance's object (its key and matrix, no components),
    // made once, which nothing applies or draws (docs/deviations.md T16)
    zd_OBJ* levelObjectOf(const cob::Instance& instance);
    std::map<const cob::Instance*, std::unique_ptr<obj::GameObject>> levelObjects_;
    // The object a ray's hit on the static MOTION stand-in gives (vt+0x14): the level object the
    // world runs (with its gamecode instance) when there's one, else a stand-in of it (its key and
    // the scene's transform), made once, which nothing applies or draws
    zd_OBJ* levelObjectOf(u32 objectKey);
    std::map<u32, std::unique_ptr<obj::GameObject>> levelObjectsByKey_;
    const cob::World* collision_ = nullptr;
    const motion::World* motion_ = nullptr;
    wor::Objects* objects_ = nullptr;
    std::vector<Cast> queued_;
};

}  // namespace physics
