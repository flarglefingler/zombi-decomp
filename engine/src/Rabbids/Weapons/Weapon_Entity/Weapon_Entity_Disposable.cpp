#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_Disposable.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"

namespace Rabbids {

Weapon_Entity_Disposable::Weapon_Entity_Disposable(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x1006B6E0: three reflected fields, instance over class defaults.
    Tuning t(values, kClassName);
    directionOffset_ = t.v("m_Throwing_Direction_OffsetForAiming");
    linearSpeed_ = t.f("m_Throwing_LinearSpeedForVelocity");
    speedByAngle_ = curveGet(t.key("m_Throwing_SpeedCoefMul_FromOpeningAngle"));
}

void Weapon_Entity_Disposable::init() {
    Weapon_Entity::init();  // 0x1006B640 -> 0x10059B80
    if (auto* p = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        p->idleEffectsCreate();  // 0x1005D080
        p->idleEffectsShow(false);  // 0x1005EF30
    }
}

void Weapon_Entity_Disposable::armingEnter() {
    Weapon_Entity::armingEnter();  // 0x1006B3A0 -> 0x10052CC0
    if (auto* p = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        p->idleEffectsShow(true);
        if (Puppet* main = p->puppetOfKind(0)) g_AIFunctionTable->OBJ_ControlRenderSet(main->object, 1);
    }
}

void Weapon_Entity_Disposable::shoot(i32 index, Gear::Vec3 pos, Gear::Vec3 dir) {
    Weapon_Entity::shoot(index, pos, dir);  // 0x1006B300 -> 0x10051190
    if (auto* p = dynamic_cast<Weapon_Puppet*>(puppet_)) {
        if (Puppet* main = p->puppetOfKind(0)) g_AIFunctionTable->OBJ_ControlRenderSet(main->object, 0);
        p->idleEffectsShow(false);
    }
}

void Weapon_Entity_Disposable::readyUpdate() {
    Weapon_Entity::readyUpdate();  // 0x1006B4C0 -> 0x10053F10; campaign (network unlimited off).
    if (clipEndless())
        if (auto* p = dynamic_cast<Weapon_Puppet*>(puppet_); p && g_AIFunctionTable->OBJ_IsRender(p->object))
            p->idleEffectsShow(true);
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
    const f32 a0 = aim_.at(0, 1), a1 = aim_.at(1, 1), a2 = aim_.at(2, 1);
    const f32 c0 = aim_.at(0, 0), c1 = aim_.at(1, 0), c2 = aim_.at(2, 0);
    OBJ* source = owner_ && owner_->puppet() ? owner_->puppet()->object : owner_ ? owner_->object : nullptr;

    if (source) {
        const Gear::Vec3 b = source->sightGet();  // vt+0x2C

        // 0x10300540: the cosine (0 unless the lengths' product is positive), clamped, acosf, signed
        const f32 lengths = (b.x * b.x + b.y * b.y + b.z * b.z) * (a0 * a0 + a1 * a1 + a2 * a2);
        f32 cosine = 0.0f;
        if (-lengths < 0.0f) cosine = (a0 * b.x + a1 * b.y + a2 * b.z) / std::sqrt(lengths);
        f32 clamped = -1.0f;
        if (0.0f <= cosine - -1.0f) clamped = cosine;
        if (1.0f - cosine < 0.0f) clamped = 1.0f;
        f32 angle = std::acos(clamped);
        if (c1 * (a2 * b.x - a0 * b.z) + c0 * (a1 * b.z - a2 * b.y) + c2 * (a0 * b.y - a1 * b.x) < 0.0f) angle = -angle;
        launchSpeed_ = linearSpeed_ * evalCurve(speedByAngle_, angle * -1.0f * 57.295776f, 1.0f);  // 0x10011490
    }

    Weapon_Entity::shootingEnter(dt);
}

Gear::Vec3 Weapon_Entity_Disposable::projectileVelocity() const {
    // 0x1006B3F0: the last shot's direction (+0x5BC) plus the world-space offset (+0x6C0), normalised
    // (1/√(y² + x² + z²)), times the launch speed (+0x6D8), in the DLL's operand order
#pragma clang fp contract(off)
    const Gear::Vec3 d = bulletDir();
    const f32 x = d.x + directionOffset_.x, y = d.y + directionOffset_.y, z = d.z + directionOffset_.z;
    const f32 s = launchSpeed_;
    const f32 inv = 1.0f / std::sqrt(y * y + x * x + z * z);

    return {s * inv * x, s * inv * y, inv * z * s};
}

}  // namespace Rabbids
