#include "Rabbids/Zombies/ZombieNavigation.h"

#include <cmath>
#include <vector>

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Reflection/Tuning.h"

// ZombieNavigation (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   compass_rose.cpp                   (no class of its own)
//   obstacle_avoidance.cpp             (no class of its own)

namespace Rabbids {

void CompassRose::init(Puppet* puppet) {
    // 0x1026CD30
    puppet_ = puppet;
    object_ = puppet->object;
    kit_ = puppet->actions().kit();
    speed_ = 0.0f;
}

i32 CompassRose::genericFor(i32 speedCategory, i32 category, bool water) {
    // 0x1026CCD0: the category itself is compared (3 a ladder, 4 crawling), not its ancestors
    const bool fast = 1 < speedCategory;
    if (category == 3) return 0x20059;
    if (category == 4) return 0x20057;
    if (water) return 0x20050 + (fast ? 1 : 0);
    if (speedCategory == 0) return 0x20058;

    return fast ? 0x2004F : 0x20057;
}

void CompassRose::update(bool command, i32 speedCategory) {
    // 0x1026CD60
    if (!command) return;
    const i32 current = puppet_->actions().generic();  // +0x21C

    // In deep water (0x10273F60: deeper than 1.2 m; docs/gameplay/water.md 5): the water moves
    const i32 g = genericFor(speedCategory, puppet_->categoryCurrent(), puppet_->inDeepWater());
    if (g == -1 || g == current) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_CurIsBlending(kit_) == 0) puppet_->playGenericAction(g, true, true, 0);  // vt+0x140
    speed_ = 0.0f;
    const i32 action = puppet_->genericLookup(g);  // 0x100D14C0 through the map (+0x218), −1 without one
    if (ai.ACT_ActionExists(kit_, action) != 0) speed_ = ai.ACT_ItemSpeedGet(kit_, action, 0);
}

u32 CompassRose::customFlags() const {
    // 0x1026CC10
    return puppet_->category(3) ? 0u : 0x16000u;
}

Gear::Vec3 CompassRose::mbMove() const {
    // 0x1026CC30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 local{};
    ai.ACT_NodeMBMoveGet(kit_, 0, puppet_->actions().node(), &local);
    Gear::Vec3 out;
    ai.OBJ_VecLocalToGlobal(object_, &local, &out);

    return out;
}

ObstacleAvoidance::~ObstacleAvoidance() {
    if (!g_physics_Interface) return;
    for (Ray& r : rays_) {
        if (r.result) g_physics_Interface->resultRelease(r.result);
        if (r.params) g_physics_Interface->queryParamsRelease(r.params);
        if (r.ray) g_physics_Interface->rayRelease(r.ray);
    }
}

void ObstacleAvoidance::load(const reflx::View& view) {
    Tuning t(view, "rabbids::ObstacleAvoidance");
    m_DistanceMax = t.f("m_DistanceMax");
    m_CoeffByDistanceCurve = curveGet(t.key("m_CoeffByDistanceCurve"));
    m_ImmediateObstacleDistanceMax = t.f("m_ImmediateObstacleDistanceMax");
    m_StaticGeometryRaycastOffset = t.f("m_StaticGeometryRaycastOffset");
}

void ObstacleAvoidance::init(Puppet* puppet) {
    // 0x1026FE80 (the rays and their params are the constructor's, 0x1026FF60's class: made here)
    puppet_ = puppet;
    physics::Interface& physics = *g_physics_Interface;
    for (Ray& r : rays_) {
        if (!r.ray) r.ray = physics.rayNew();
        if (!r.params) r.params = physics.queryParamsNew();
    }

    reset();
}

void ObstacleAvoidance::reset() {
    // 0x1026FEA0: the flags and the sums cleared, the pending results released (physics vt+0xB8),
    // the rays and params reset (their vt+4: [I] the stand-in's are set afresh on each cast)
    bothRaysHit_ = actorNear_ = false;
    weights_ = angles_ = 0.0f;
    for (Ray& r : rays_)
        if (r.result) {
            g_physics_Interface->resultRelease(r.result);
            r.result = nullptr;
        }
}

void ObstacleAvoidance::contrib(Gear::Vec3 p, f32 near, bool* flag) {
    // 0x1026F870: the point into the puppet's frame (the matrix +0x50 transposed, 0x100246B0)
#pragma clang fp contract(off)
    const f32* m = matrix_.m;
    const f32 dx = p.x - pos_.x, dy = p.y - pos_.y, dz = p.z - pos_.z;
    const f32 qx = m[0] * dx + m[1] * dy + m[2] * dz;
    const f32 qy = m[4] * dx + m[5] * dy + m[6] * dz;
    const f32 qz = m[8] * dx + m[9] * dy + m[10] * dz;

    // The angle from the sight toward the left (atan2(−x, y), __libm_sse2_atan2 in double), wrapped
    f32 a = f32(std::atan2(double(-qx), double(qy)));
    a = a - f32(int(a * 0.15915494f)) * 6.2831855f;
    if (3.1415927f < std::fabs(a)) a = a - (a < 0.0f ? -1.0f : 1.0f) * 6.2831855f;
    if (!(std::fabs(a) < 1.5707964f)) return;
    const f32 sign = 0.0f <= a ? 1.0f : -1.0f;
    const f32 dist = std::sqrt(qy * qy + qx * qx + qz * qz);
    if (m_CoeffByDistanceCurve) {
        const f32 w = g_AIFunctionTable->MTH_FloatCurve(m_CoeffByDistanceCurve, dist);
        const f32 m1 = 1.0f - k_ * (a < 0.0f ? -1.0f : 1.0f);
        f32 c = 0.2f;

        if (0.0f <= m1 - 0.2f) c = m1;
        if (1.0f - m1 < 0.0f) c = 1.0f;
        angles_ = c * w * (1.5707964f - std::fabs(a)) * sign + angles_;
        weights_ = weights_ + c * w;
    }

    if (dist < near) *flag = true;
}

f32 ObstacleAvoidance::compute(f32 distance, f32 k) {
    // 0x1026FAE0
#pragma clang fp contract(off)
    physics::Interface& physics = *g_physics_Interface;
    OBJ* object = puppet_->object;
    k_ = k;
    pos_ = object->posGet();      // vt+0x18
    sight_ = object->sightGet();  // vt+0x2C
    right_ = object->xAxisGet();  // vt+0x24
    object->matrixGetM44(&matrix_);
    f32 near = m_ImmediateObstacleDistanceMax;
    bothRaysHit_ = actorNear_ = false;

    // The range: the distance to the target, at least 1.1 × the immediate distance, at most the
    // maximum
    f32 range = near * 1.1f;
    if (0.0f <= distance - near * 1.1f) range = distance;
    if (m_DistanceMax - distance < 0.0f) range = m_DistanceMax;
    if (range - near < 0.0f) near = range;

    // The other actors (0x10291D10: the enemy manager's alive rabbids::Actors within the range)
    std::vector<Entity*> actors;
    if (EnemyManager* em = EnemyManager::instance()) em->actorsWithin(pos_, range, actors);
    weights_ = angles_ = 0.0f;
    for (Entity* a : actors)
        if (a != puppet_->entity()) contrib(a->object->posGet(), near, &actorNear_);

    // The two rays (left, right), from 0.5 m above the feet along the sight × the range, query mask
    // 0x1002, world 0, one hit, queued in context 1: each frame the last frame's results are read
    // first
    const Gear::Vec3 delta{sight_.x * range, sight_.y * range, sight_.z * range};
    const Gear::Vec3 base{pos_.x + 0.0f * 0.5f, pos_.y + 0.0f * 0.5f, pos_.z + 1.0f * 0.5f};
    const Gear::Vec3 origins[2] = {
        {base.x - right_.x * m_StaticGeometryRaycastOffset, base.y - right_.y * m_StaticGeometryRaycastOffset,
         base.z - right_.z * m_StaticGeometryRaycastOffset},
        {right_.x * m_StaticGeometryRaycastOffset + base.x, right_.y * m_StaticGeometryRaycastOffset + base.y,
         right_.z * m_StaticGeometryRaycastOffset + base.z}};
    bool hit[2] = {false, false};
    for (int i = 0; i < 2; i++) {
        Ray& r = rays_[i];
        if (r.result && r.result->countGet() != 0)
            if (const physics::CastHit* h = r.result->hitGet(0)) contrib(h->position, near, &hit[i]);
        if (r.result) {
            physics.resultRelease(r.result);
            r.result = nullptr;
        }

        r.ray->set(&origins[i], &delta);
        r.params->queryMaskSet(0x1002, 0);
        physics::World* world = physics.worldGet(0);
        r.ray->commit();
        r.params->commit();
        r.result = physics.castRayWorld(1, world, r.ray, 1, r.params);
    }

    bothRaysHit_ = hit[0] && hit[1];
    f32 yaw = angles_;
    if (1.0f < weights_) yaw = yaw / weights_;
    return yaw;
}

}  // namespace Rabbids
