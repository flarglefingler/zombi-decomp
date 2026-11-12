// rabbids::BunnyPuppet's anti-penetration (0x1008CD50, the first step of the after-physics callback
// 0x100867A0): a zombie's hips pushed out of a keyframed body its limbs lean into.
// docs/gameplay/zombies.md 2.3, docs/deviations.md T309.

#include <cmath>

#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kHips = 0xDED10611;
constexpr f32 kEpsilon = 0.01f;       // DAT_103199f4: a push direction's smallest component
constexpr f32 kScoreMin = 1e-4f;      // DAT_1031afd0
constexpr f32 kReachHeightMin = 0.2f; // DAT_1031afdc
constexpr f32 kReachRate = 6.0f;      // DAT_1031ee4c
constexpr f32 kShiftRateMin = 3.0f;   // DAT_1031ee40
constexpr f32 kShiftRateStill = 0.5f; // DAT_10319a04
constexpr f32 kShiftMin = 0.001f;     // DAT_10320588
}  // namespace

void BunnyPuppet::antiPenetrationInit() {
    // The bones' lists of 0x1008E180 (before its tail): +0xAD0 for a body on its feet (the neck 0.4 m,
    // four hand and forearm bones 0.2 m, two leg bones 0.3 m), +0xAE0 for the others (the neck and the
    // four 0.2 m bones); the correction cleared; the pending cast and the ray's and the params' state
    // let go (the ray and the params are the constructor's, 0x10085A50: made here, as the obstacle
    // avoidance's)
    penetrationBones_ = {{kNeck, 0.4f},      {0xB675F36C, 0.2f}, {0x75F94D30, 0.2f}, {0x89B93A80, 0.2f},
                         {0x7257A1AA, 0.2f}, {0x060DF401, 0.3f}, {0x863D09FC, 0.3f}};
    penetrationBonesLow_ = {{kNeck, 0.4f}, {0xB675F36C, 0.2f}, {0x75F94D30, 0.2f}, {0x89B93A80, 0.2f},
                            {0x7257A1AA, 0.2f}};
    penetrationShift_ = {};
    physics::Interface& physics = *g_physics_Interface;
    if (penetrationResult_) {
        physics.zd_ResultRelease(penetrationResult_);  // vt+0xB8
        penetrationResult_ = nullptr;
    }
    if (!penetrationRay_) penetrationRay_ = physics.zd_RayNew();
    if (!penetrationParams_) penetrationParams_ = physics.zd_QueryParamsNew();
    penetrationParams_->zd_Reset();  // vt+4 ([I] the ray's own vt+4: the stand-in's is set afresh on each cast)
}

void BunnyPuppet::antiPenetrationRelease() {
    if (!g_physics_Interface) return;
    if (penetrationResult_) g_physics_Interface->zd_ResultRelease(penetrationResult_);
    if (penetrationParams_) g_physics_Interface->zd_QueryParamsRelease(penetrationParams_);
    if (penetrationRay_) g_physics_Interface->zd_RayRelease(penetrationRay_);
    penetrationResult_ = nullptr;
    penetrationParams_ = nullptr;
    penetrationRay_ = nullptr;
}

void BunnyPuppet::antiPenetration(f32 dt) {
    // 0x1008CD50
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& physics = *g_physics_Interface;

    // Which bones push: with the DYN's flag 2 clear, those of the body's stance (the second list in
    // category 7 or 4); with it set, no push-out is measured and the second list stands
    bool measure = false;
    bool low = false;
    if ((ai.DYN_ZDMFlagsGet(dyn_, 0) & 2) == 0) {
        measure = true;
        low = category(7) || category(4);  // 0x102720B0
    } else {
        low = true;
    }

    // The direction the animation's magic box ends in (+0x124): any component past 0.01
    const core::Vec3 dir = actions_.mbFinal();
    const bool hasDir = kEpsilon < std::fabs(dir.x) || kEpsilon < std::fabs(dir.y) || kEpsilon < std::fabs(dir.z);

    // The bone whose horizontal offset, taken out to its radius, lies most along the direction (or,
    // without one, is the longest): that offset (x, y; z 0) and the bone's height above the object
    f32 best = 0.0f;
    f32 wantedX = 0.0f, wantedY = 0.0f, wantedZ = 0.0f;  // (the original's stack, unread unless a bone scored)
    core::Mat4 matrix;
    object->zd_MatrixGetM44(&matrix);  // vt+0x3C
    if (measure) {
        const std::vector<PenetrationBone>& bones = low ? penetrationBonesLow_ : penetrationBones_;
        for (const PenetrationBone& b : bones) {
            core::Vec3 p{};
            ai.SKL_GlobalTranslationGet(skeleton(), i64(i32(b.bone)), &p);
            f32 x = p.x - matrix.m[12];
            f32 y = p.y - matrix.m[13];
            const f32 height = p.z - matrix.m[14];
            f32 length = std::sqrt(y * y + x * x);
            f32 scale = (b.radius + length) / length;
            x = x * scale;
            y = y * scale;
            const f32 z = scale * 0.0f;
            f32 score;
            if (!hasDir)
                score = y * y + x * x + z * z;
            else
                score = y * dir.y + x * dir.x + dir.z * z;
            if (best < score) {
                wantedX = x;
                wantedY = y;
                best = score;
                wantedZ = height;
                if (0.0f <= kReachHeightMin - height) wantedZ = kReachHeightMin;
            }
        }
    }

    // The last cast's answer (context 1, read a frame late): the first keyframed body it hit, the
    // reach (+0xAF0) taken out by what the hit lies short of it
    core::Vec3 target{};  // the correction wanted (local_34, local_28, local_18)
    if (penetrationResult_ && penetrationResult_->zd_CountGet() != 0) {
        const i32 count = penetrationResult_->zd_CountGet();
        for (i32 i = 0; i < count; i++) {
            const physics::zd_CastHit* hit = penetrationResult_->zd_HitGet(i);
            if (!hit->zd_BodyKeyframedGet()) continue;  // vt+0x100
            const f32 beyond = hit->distance - std::sqrt(penetrationReach_.y * penetrationReach_.y +
                                                          penetrationReach_.x * penetrationReach_.x);
            target = {penetrationReach_.x * beyond, penetrationReach_.y * beyond, beyond * 0.0f};
            break;
        }
    }
    const core::Vec3 shift = penetrationShift_;  // (local_20, local_24, local_1c)
    if (penetrationResult_) {
        physics.zd_ResultRelease(penetrationResult_);  // vt+0xB8
        penetrationResult_ = nullptr;
    }
    penetrationParams_->zd_Reset();  // vt+4 (and the ray's: the stand-in's is set afresh below)

    // The reach: back to nothing, and, when a bone scored, moved 6 m/s toward the wanted offset (its
    // height the ray's) and the ray cast from the object along it, for the next frame's answer
    const core::Vec3 reach = penetrationReach_;
    penetrationReach_ = {};
    if (kScoreMin < best) {
        const f32 dx = wantedX - reach.x;
        const f32 dy = wantedY - reach.y;
        const f32 dz = wantedZ - reach.z;
        f32 inverse = dy * dy + dx * dx + dz * dz;
        if (inverse != 0.0f) inverse = 1.0f / std::sqrt(inverse);
        f32 t = dt * kReachRate * inverse;
        if (1.0f - t < 0.0f) t = 1.0f;
        f32 u = t;
        if (t < 0.0f) u = 0.0f;
        if (1.0f - t < 0.0f) u = 1.0f;
        penetrationReach_.y = u * dy + reach.y;
        penetrationReach_.x = u * dx + reach.x;
        penetrationReach_.z = u * dz + reach.z;
        // The ray from the object's position, at the reach's height, along the reach (z 0)
        const core::Vec3 origin{matrix.m[12], matrix.m[13], penetrationReach_.z};
        const core::Vec3 delta{penetrationReach_.x, penetrationReach_.y, 0.0f};
        penetrationRay_->zd_Set(&origin, &delta);  // vt+8
        penetrationParams_->zd_QueryMaskSet(0x1002, 0);
        penetrationParams_->zd_IgnoreObject(object);  // vt+0xC
        physics::zd_World* world = physics.zd_WorldGet(0);
        penetrationRay_->zd_Commit();    // vt+0x10
        penetrationParams_->zd_Commit();  // vt+8
        if (penetrationResult_) physics.zd_ResultRelease(penetrationResult_);
        penetrationResult_ = physics.zd_CastRayWorld(1, world, penetrationRay_, 3, penetrationParams_);
    }

    // The shift (+0xAFC) moves toward the wanted one: 0.5 m/s, or with a direction the larger of 3 and
    // twice the maximum speed
    if (target.x != shift.x || target.y != shift.y || target.z != shift.z) {
        f32 rate = kShiftRateStill;
        if (hasDir) {
            const f32 m = maxSpeed();  // vt+0xA4
            rate = kShiftRateMin;
            if (kShiftRateMin - m * 2.0f < 0.0f) rate = m * 2.0f;
        }
        const f32 dx = target.x - shift.x;
        const f32 dy = target.y - shift.y;
        const f32 dz = target.z - shift.z;
        f32 inverse = dy * dy + dx * dx + dz * dz;
        if (inverse != 0.0f) inverse = 1.0f / std::sqrt(inverse);
        f32 t = rate * dt * inverse;
        if (1.0f - t < 0.0f) t = 1.0f;
        f32 u = t;
        if (t < 0.0f) u = 0.0f;
        if (1.0f - t < 0.0f) u = 1.0f;
        penetrationShift_ = {u * dx + shift.x, u * dy + shift.y, u * dz + shift.z};
    }

    // The hips moved by it
    if (kShiftMin < std::fabs(penetrationShift_.x) || kShiftMin < std::fabs(penetrationShift_.y) ||
        kShiftMin < std::fabs(penetrationShift_.z)) {
        core::Vec3 hips{};
        ai.SKL_GlobalTranslationGet(skeleton(), i64(i32(kHips)), &hips);
        hips = {penetrationShift_.x + hips.x, penetrationShift_.y + hips.y, hips.z + penetrationShift_.z};
        ai.SKL_GlobalTranslationSet(skeleton(), i64(i32(kHips)), &hips);
    }
}

}  // namespace rabbids
