#pragma once

#include <map>
#include <memory>
#include <vector>

#include "abi/physics.h"

namespace cob {
class World;
}
namespace motion {
class Modifier;
class World;
}
namespace wor {
class Objects;
}

// The engine's physics::Interface (abi/physics.h; the exe's object 0x63FB60): the queries the
// gamecode makes of the physics library. [I] MOTION, the library's world, isn't implemented
// (docs/formats/motion.md): world 0's rays hit the collision objects the DYNs walk on instead
// (cob::World::rayCast; docs/deviations.md T8), and so do its sphere sweeps (cob::World::sphereCast), and a hit's surface (vt+0xC) is read from the
// level's static MOTION mesh bodies the same segment crosses (motion::World; T16). Its capsule
// sweeps (the melee hit tests) hit those collision objects and the run-time objects' bone-linked
// MOTION bodies (a zombie's ragdoll, motion/modifier.h) placed at their bones (physics/
// capsule_cast.h). Queries run when their context's queries are run (vt+0xFC), as in the exe.
namespace physics {

class Queries final : public Interface {
public:
    Queries();
    ~Queries();
    // What world 0's rays hit (null for nothing), and the MOTION bodies their hits' surfaces come
    // from (null: none, every surface 0).
    void setCollision(const cob::World* world) { collision_ = world; }
    void setMotion(const motion::World* world) { motion_ = world; }
    // The run-time objects whose MOTION bodies the capsule sweeps hit (null: none)
    void setObjects(const wor::Objects* objects) { objects_ = objects; }

    zd_World* zd_WorldGet(i32 index) override;
    // vt+0x2C: [I] MOTION isn't simulated: a run-time MOTION component's (motion::Modifier) bodies,
    // a bone-linked one at its bone as the capsule sweep sees it, the others at the object, with
    // no collision to switch (docs/deviations.md T37); none for another modifier
    zd_Entity* zd_EntityGet(zd_MDF* motion) override;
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
    // vt+0x10C: [I] 0, as the engine option `RagdollMaxCount` without a value gives: MOTION isn't
    // simulated, so the gamecode takes its paths without a ragdoll (the enemy manager's cap,
    // docs/deviations.md T38)
    u32 zd_RagdollMaxCountGet() const override { return 0; }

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
    const cob::World* collision_ = nullptr;
    const motion::World* motion_ = nullptr;
    const wor::Objects* objects_ = nullptr;
    std::vector<Cast> queued_;
};

}  // namespace physics
