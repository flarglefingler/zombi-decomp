#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_Disposable.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

// rabbids::Weapon_Entity_Disposable (Weapon_Entity_Disposable.h): the hand grenade, molotov and flare. Its arming,
// shot and ready states show and hide the puppet's idle effects; its shooting state works out the launch speed from
// the owner's view pitch and its projectile velocity is the shot's direction plus an offset, at that speed.
// Was: weapon_entity_disposable.cpp (a case-only rename).
// Specified by docs/gameplay/throwables.md.

namespace Rabbids {

namespace {

// Radians to degrees (0x1006B530: the data's curve takes the pitch in degrees)
constexpr f32 kDegreesPerRadian = 57.295776f;

#ifdef ZD_VR
constexpr f32 kHandThrowGain = 2.5f;  // a controller is not thrown as hard as what it stands for
#endif

}  // namespace

Weapon_Entity_Disposable::Weapon_Entity_Disposable(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x1006B6E0: three reflected fields, instance over class defaults.
    Tuning tuning(values, kClassName);
    directionOffset_ = tuning.readVec3("m_Throwing_Direction_OffsetForAiming");
    linearSpeed_ = tuning.readFloat("m_Throwing_LinearSpeedForVelocity");
    speedByAngle_ = curveGet(tuning.readKey("m_Throwing_SpeedCoefMul_FromOpeningAngle"));
}

void Weapon_Entity_Disposable::init() {
    Weapon_Entity::init();  // 0x1006B640 -> 0x10059B80
    if (auto* weaponPuppet = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        weaponPuppet->idleEffectsCreate();     // 0x1005D080
        weaponPuppet->idleEffectsShow(false);  // 0x1005EF30
    }
}

void Weapon_Entity_Disposable::armingEnter() {
    Weapon_Entity::armingEnter();  // 0x1006B3A0 -> 0x10052CC0
    if (auto* weaponPuppet = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        weaponPuppet->idleEffectsShow(true);
        if (Puppet* mainPuppet = weaponPuppet->puppetOfKind(0))
            g_AIFunctionTable->OBJ_ControlRenderSet(mainPuppet->object, 1);
    }
}

void Weapon_Entity_Disposable::shoot(i32 index, Gear::Vec3 pos, Gear::Vec3 dir) {
    Weapon_Entity::shoot(index, pos, dir);  // 0x1006B300 -> 0x10051190
    if (auto* weaponPuppet = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        if (Puppet* mainPuppet = weaponPuppet->puppetOfKind(0))
            g_AIFunctionTable->OBJ_ControlRenderSet(mainPuppet->object, 0);
        weaponPuppet->idleEffectsShow(false);
    }
}

void Weapon_Entity_Disposable::readyUpdate() {
    Weapon_Entity::readyUpdate();  // 0x1006B4C0 -> 0x10053F10; campaign (network unlimited off).
    if (clipEndless())
        if (auto* weaponPuppet = dynamic_cast<Weapon_Puppet*>(puppet_);
            weaponPuppet && g_AIFunctionTable->OBJ_IsRender(weaponPuppet->object))
            weaponPuppet->idleEffectsShow(true);
}

void Weapon_Entity_Disposable::shootingEnter(f32 dt) {
    // 0x1006B530 -> 0x10300540(aim Y +0x524, sight, aim X +0x514): the angle from the aim's Y (the
    // view's sight) to the sight (vt+0x2C) of the owner's puppet's object (its own object without a
    // puppet), negative when (aim Y × sight) points against the aim's X: the view's pitch, up
    // positive once negated. The data's curve takes it in degrees (×−1 × 57.295776), and the launch
    // speed (+0x6D8) is m_Throwing_LinearSpeedForVelocity × that (1 without a curve).
    // docs/gameplay/throwables.md 1, 8 (the banking, vt+0x34, read here before made every level
    // throw the curve's −60° end: 5.7 m/s).
#pragma clang fp contract(off)
    const f32 aimY0 = aim_.at(0, 1);
    const f32 aimY1 = aim_.at(1, 1);
    const f32 aimY2 = aim_.at(2, 1);
    const f32 aimX0 = aim_.at(0, 0);
    const f32 aimX1 = aim_.at(1, 0);
    const f32 aimX2 = aim_.at(2, 0);
    OBJ* source = owner_ && owner_->puppet() ? owner_->puppet()->object : owner_ ? owner_->object : nullptr;

    if (source) {
        const Gear::Vec3 sight = source->sightGet();  // vt+0x2C

        // 0x10300540: the cosine (0 unless the lengths' product is positive), clamped, acosf, signed
        const f32 lengths = (sight.x * sight.x + sight.y * sight.y + sight.z * sight.z) *
                            (aimY0 * aimY0 + aimY1 * aimY1 + aimY2 * aimY2);
        f32 cosine = 0.0f;

        if (-lengths < 0.0f) cosine = (aimY0 * sight.x + aimY1 * sight.y + aimY2 * sight.z) / std::sqrt(lengths);
        f32 clamped = -1.0f;
        if (0.0f <= cosine - -1.0f) clamped = cosine;
        if (1.0f - cosine < 0.0f) clamped = 1.0f;
        f32 angle = std::acos(clamped);
        if (aimX1 * (aimY2 * sight.x - aimY0 * sight.z) + aimX0 * (aimY1 * sight.z - aimY2 * sight.y) +
                aimX2 * (aimY0 * sight.y - aimY1 * sight.x) <
            0.0f)
            angle = -angle;
        launchSpeed_ = linearSpeed_ * evalCurve(speedByAngle_, angle * -1.0f * kDegreesPerRadian, 1.0f);  // 0x10011490
    }

    Weapon_Entity::shootingEnter(dt);
}

Gear::Vec3 Weapon_Entity_Disposable::projectileVelocity() const {
    // 0x1006B3F0: the last shot's direction (+0x5BC) plus the world-space offset (+0x6C0), normalised
    // (1/√(y² + x² + z²)), times the launch speed (+0x6D8), in the DLL's operand order
#pragma clang fp contract(off)
#ifdef ZD_VR
    if (const auto* thrower = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;
        thrower && thrower->handThrows()) {
        // The player's own throw goes where the hand went, no harder than the game's
        const Gear::Vec3 hand = thrower->handThrow();
        const f32 speed = std::sqrt(Gear::dot(hand, hand));
        return hand * (std::fmin(speed * kHandThrowGain, linearSpeed_) / speed);
    }
#endif
    const Gear::Vec3 direction = bulletDir();
    const f32 x = direction.x + directionOffset_.x;
    const f32 y = direction.y + directionOffset_.y;
    const f32 z = direction.z + directionOffset_.z;
    const f32 speed = launchSpeed_;
    const f32 inverseLength = 1.0f / std::sqrt(y * y + x * x + z * z);

    return {speed * inverseLength * x, speed * inverseLength * y, inverseLength * z * speed};
}

}  // namespace Rabbids
