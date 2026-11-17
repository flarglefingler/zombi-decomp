// ZombieNavigation.cpp: how a zombie picks its way (see ZombieNavigation.h). rabbids::CompassRose chooses the
// locomotion action of a BaseEnemy_Puppet and keeps its speed; rabbids::ObstacleAvoidance computes the yaw that
// takes the zombie round the other actors and the walls ahead, from the actors' positions and two rays.
// Was: compass_rose.cpp, obstacle_avoidance.cpp (wave 4.2).
// Specified in docs/gameplay/zombies.md 7.4 (the compass rose) and 6.5 (the obstacle avoidance).

#include "Rabbids/Bunnies/ZombieNavigation.h"

#include <cmath>
#include <vector>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {

// The move generics the compass rose asks the body for (0x1026CCD0); each is an id of the body's generic map.
constexpr i32 kGenericMoveCloseRange = 0x2004F;  // the zombie is close to its target
constexpr i32 kGenericMoveWater = 0x20050;       // in water, a slow category (+1 for a fast one: 0x20051)
constexpr i32 kGenericMoveWalk = 0x20057;        // walking, and crawling
constexpr i32 kGenericMoveRoam = 0x20058;        // roaming (the speed category 0)
constexpr i32 kGenericMoveLadder = 0x20059;      // on a ladder

// The body categories the generic depends on (0x1026CCD0 compares the category itself, not its ancestors).
constexpr i32 kCategoryLadder = 3;
constexpr i32 kCategoryCrawling = 4;

// The custom flags a command adds (0x1026CC10): the magic box's direction and speed, and bit 0x10000.
constexpr u32 kCustomFlagsMagicBox = 0x16000;

// The query mask of the avoidance's two rays (0x1026FAE0), in the low word (the high word is 0).
constexpr u32 kRayQueryMask = 0x1002;

// The cast of the rays (0x1026FAE0): the physics context they are queued in, and how many hits one asks for.
constexpr i32 kRayContext = 1;
constexpr i32 kRayMaxHits = 1;

// The rays start this high above the feet (0x1026FAE0: the position plus (0, 0, 1) times it).
constexpr f32 kRayHeight = 0.5f;

// The immediate distance times this is the least the range reaches (0x1026FAE0).
constexpr f32 kMinRangeFactor = 1.1f;

// The weight of a contribution is clamped between this and 1 (0x1026F870).
constexpr f32 kMinSideWeight = 0.2f;

// Angles in radians, as the DLL spells them (0x1026F870 wraps an angle into (-pi, pi]).
constexpr f32 kPi = 3.1415927f;
constexpr f32 kHalfPi = 1.5707964f;
constexpr f32 kTwoPi = 6.2831855f;
constexpr f32 kInverseTwoPi = 0.15915494f;

}  // namespace

void CompassRose::init(Puppet* puppet) {
    // 0x1026CD30
    puppet_ = puppet;
    object_ = puppet->object;
    kit_ = puppet->actions().kit();
    speed_ = 0.0f;
}

i32 CompassRose::genericFor(i32 speedCategory, i32 category, bool inWater) {
    // 0x1026CCD0: the category itself is compared (3 a ladder, 4 crawling), not its ancestors
    const bool fast = 1 < speedCategory;

    if (category == kCategoryLadder) return kGenericMoveLadder;
    if (category == kCategoryCrawling) return kGenericMoveWalk;
    if (inWater) return kGenericMoveWater + (fast ? 1 : 0);
    if (speedCategory == 0) return kGenericMoveRoam;

    return fast ? kGenericMoveCloseRange : kGenericMoveWalk;
}

void CompassRose::update(bool command, i32 speedCategory) {
    // 0x1026CD60
    if (!command) return;

    const i32 currentGeneric = puppet_->actions().generic();  // +0x21C

    // In deep water (0x10273F60: deeper than 1.2 m; docs/gameplay/water.md 5): the water moves
    const i32 generic = genericFor(speedCategory, puppet_->categoryCurrent(), puppet_->inDeepWater());
    if (generic == -1 || generic == currentGeneric) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.ACT_CurIsBlending(kit_) == 0) puppet_->playGenericAction(generic, true, true, 0);  // vt+0x140

    speed_ = 0.0f;
    const i32 action = puppet_->genericLookup(generic);  // 0x100D14C0 through the map (+0x218), −1 without one
    if (ai.ACT_ActionExists(kit_, action) != 0) speed_ = ai.ACT_ItemSpeedGet(kit_, action, 0);
}

u32 CompassRose::customFlags() const {
    // 0x1026CC10
    return puppet_->category(kCategoryLadder) ? 0u : kCustomFlagsMagicBox;
}

Gear::Vec3 CompassRose::mbMove() const {
    // 0x1026CC30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    Gear::Vec3 local{};
    ai.ACT_NodeMBMoveGet(kit_, 0, puppet_->actions().node(), &local);

    Gear::Vec3 global;
    ai.OBJ_VecLocalToGlobal(object_, &local, &global);

    return global;
}

ObstacleAvoidance::~ObstacleAvoidance() {
    if (!g_physics_Interface) return;

    for (Ray& ray : rays_) {
        if (ray.result) g_physics_Interface->resultRelease(ray.result);
        if (ray.params) g_physics_Interface->queryParamsRelease(ray.params);
        if (ray.ray) g_physics_Interface->rayRelease(ray.ray);
    }
}

void ObstacleAvoidance::load(const reflx::View& view) {
    Tuning tuning(view, "rabbids::ObstacleAvoidance");
    m_DistanceMax = tuning.readFloat("m_DistanceMax");
    m_CoeffByDistanceCurve = curveGet(tuning.readKey("m_CoeffByDistanceCurve"));
    m_ImmediateObstacleDistanceMax = tuning.readFloat("m_ImmediateObstacleDistanceMax");
    m_StaticGeometryRaycastOffset = tuning.readFloat("m_StaticGeometryRaycastOffset");
}

void ObstacleAvoidance::init(Puppet* puppet) {
    // 0x1026FE80 (the rays and their params are the constructor's, 0x1026FF60's class: made here)
    puppet_ = puppet;
    physics::Interface& physics = *g_physics_Interface;

    for (Ray& ray : rays_) {
        if (!ray.ray) ray.ray = physics.rayNew();
        if (!ray.params) ray.params = physics.queryParamsNew();
    }

    reset();
}

void ObstacleAvoidance::reset() {
    // 0x1026FEA0: the flags and the sums cleared, the pending results released (physics vt+0xB8),
    // the rays and params reset (their vt+4: [I] the stand-in's are set afresh on each cast)
    bothRaysHit_ = actorNear_ = false;
    weights_ = angles_ = 0.0f;

    for (Ray& ray : rays_) {
        if (ray.result) {
            g_physics_Interface->resultRelease(ray.result);
            ray.result = nullptr;
        }
    }
}

void ObstacleAvoidance::contrib(Gear::Vec3 point, f32 immediateDistance, bool* nearFlag) {
    // 0x1026F870: the point into the puppet's frame (the matrix +0x50 transposed, 0x100246B0)
#pragma clang fp contract(off)
    const f32* matrix = matrix_.m;
    const f32 dx = point.x - pos_.x, dy = point.y - pos_.y, dz = point.z - pos_.z;
    const f32 localX = matrix[0] * dx + matrix[1] * dy + matrix[2] * dz;
    const f32 localY = matrix[4] * dx + matrix[5] * dy + matrix[6] * dz;
    const f32 localZ = matrix[8] * dx + matrix[9] * dy + matrix[10] * dz;

    // The angle from the sight toward the left (atan2(−x, y), __libm_sse2_atan2 in double), wrapped
    f32 angle = f32(std::atan2(double(-localX), double(localY)));
    angle = angle - f32(int(angle * kInverseTwoPi)) * kTwoPi;
    if (kPi < std::fabs(angle)) angle = angle - (angle < 0.0f ? -1.0f : 1.0f) * kTwoPi;

    // Only what is in front counts
    if (!(std::fabs(angle) < kHalfPi)) return;

    const f32 sign = 0.0f <= angle ? 1.0f : -1.0f;
    const f32 distance = std::sqrt(localY * localY + localX * localX + localZ * localZ);

    if (m_CoeffByDistanceCurve) {
        const f32 weight = g_AIFunctionTable->MTH_FloatCurve(m_CoeffByDistanceCurve, distance);
        const f32 sideFactor = 1.0f - k_ * (angle < 0.0f ? -1.0f : 1.0f);
        f32 coefficient = kMinSideWeight;

        if (0.0f <= sideFactor - kMinSideWeight) coefficient = sideFactor;
        if (1.0f - sideFactor < 0.0f) coefficient = 1.0f;

        angles_ = coefficient * weight * (kHalfPi - std::fabs(angle)) * sign + angles_;
        weights_ = weights_ + coefficient * weight;
    }

    if (distance < immediateDistance) *nearFlag = true;
}

f32 ObstacleAvoidance::compute(f32 distanceToTarget, f32 sideBias) {
    // 0x1026FAE0
#pragma clang fp contract(off)
    physics::Interface& physics = *g_physics_Interface;
    OBJ* object = puppet_->object;

    k_ = sideBias;
    pos_ = object->posGet();      // vt+0x18
    sight_ = object->sightGet();  // vt+0x2C
    right_ = object->xAxisGet();  // vt+0x24
    object->matrixGetM44(&matrix_);

    f32 immediateDistance = m_ImmediateObstacleDistanceMax;
    bothRaysHit_ = actorNear_ = false;

    // The range: the distance to the target, at least 1.1 × the immediate distance, at most the
    // maximum
    f32 range = immediateDistance * kMinRangeFactor;
    if (0.0f <= distanceToTarget - immediateDistance * kMinRangeFactor) range = distanceToTarget;
    if (m_DistanceMax - distanceToTarget < 0.0f) range = m_DistanceMax;
    if (range - immediateDistance < 0.0f) immediateDistance = range;

    // The other actors (0x10291D10: the enemy manager's alive rabbids::Actors within the range)
    std::vector<Entity*> others;
    if (EnemyManager* enemies = EnemyManager::instance()) enemies->actorsWithin(pos_, range, others);

    weights_ = angles_ = 0.0f;
    for (Entity* other : others) {
        if (other != puppet_->entity()) contrib(other->object->posGet(), immediateDistance, &actorNear_);
    }

    // The two rays (left, right), from 0.5 m above the feet along the sight × the range, query mask
    // 0x1002, world 0, one hit, queued in context 1: each frame the last frame's results are read
    // first
    const Gear::Vec3 rayDelta{sight_.x * range, sight_.y * range, sight_.z * range};
    const Gear::Vec3 rayBase{pos_.x + 0.0f * kRayHeight, pos_.y + 0.0f * kRayHeight, pos_.z + 1.0f * kRayHeight};
    const Gear::Vec3 origins[2] = {
        {rayBase.x - right_.x * m_StaticGeometryRaycastOffset, rayBase.y - right_.y * m_StaticGeometryRaycastOffset,
         rayBase.z - right_.z * m_StaticGeometryRaycastOffset},
        {right_.x * m_StaticGeometryRaycastOffset + rayBase.x, right_.y * m_StaticGeometryRaycastOffset + rayBase.y,
         right_.z * m_StaticGeometryRaycastOffset + rayBase.z}};

    bool rayHit[2] = {false, false};
    for (int i = 0; i < 2; i++) {
        Ray& ray = rays_[i];

        // The last frame's result of this ray
        if (ray.result && ray.result->countGet() != 0) {
            if (const physics::CastHit* castHit = ray.result->hitGet(0)) {
                contrib(castHit->position, immediateDistance, &rayHit[i]);
            }
        }

        if (ray.result) {
            physics.resultRelease(ray.result);
            ray.result = nullptr;
        }

        // This frame's cast, read next frame
        ray.ray->set(&origins[i], &rayDelta);
        ray.params->queryMaskSet(kRayQueryMask, 0);
        physics::World* world = physics.worldGet(0);
        ray.ray->commit();
        ray.params->commit();
        ray.result = physics.castRayWorld(kRayContext, world, ray.ray, kRayMaxHits, ray.params);
    }

    bothRaysHit_ = rayHit[0] && rayHit[1];

    f32 yaw = angles_;
    if (1.0f < weights_) yaw = yaw / weights_;

    return yaw;
}

}  // namespace Rabbids
