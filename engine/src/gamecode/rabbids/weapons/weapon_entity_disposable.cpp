#include "rabbids/weapons/weapon_entity_disposable.h"

#include <algorithm>
#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_puppet.h"

namespace rabbids {

Weapon_Entity_Disposable::Weapon_Entity_Disposable(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x1006B6E0: three reflected fields, instance over class defaults.
    Tuning t(values, kClassName);
    directionOffset_ = t.v("m_Throwing_Direction_OffsetForAiming");
    linearSpeed_ = t.f("m_Throwing_LinearSpeedForVelocity");
    speedByAngle_ = curveGet(t.key("m_Throwing_SpeedCoefMul_FromOpeningAngle"));
}

void Weapon_Entity_Disposable::zd_Init() {
    Weapon_Entity::zd_Init();  // 0x1006B640 -> 0x10059B80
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

void Weapon_Entity_Disposable::shoot(i32 index, core::Vec3 pos, core::Vec3 dir) {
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
    // 0x1006B530 -> 0x10300540: signed angle from aim Y to the owner's banking,
    // signed about aim X; negate and convert to degrees for the data's speed curve.
#pragma clang fp contract(off)
    const core::Vec3 y{aim_.at(0, 1), aim_.at(1, 1), aim_.at(2, 1)};
    const core::Vec3 x{aim_.at(0, 0), aim_.at(1, 0), aim_.at(2, 0)};
    zd_OBJ* source = owner_ && owner_->puppet() ? owner_->puppet()->object : owner_ ? owner_->object : nullptr;
    if (source) {
        const core::Vec3 banking = source->zd_BankingGet();
        const f32 lengths = core::dot(y, y) * core::dot(banking, banking);
        const f32 cosine = lengths > 0 ? core::dot(y, banking) / std::sqrt(lengths) : 0;
        f32 angle = std::acos(std::clamp(cosine, -1.0f, 1.0f));
        if (core::dot(x, core::cross(y, banking)) < 0) angle = -angle;
        launchSpeed_ = linearSpeed_ * evalCurve(speedByAngle_, angle * -1.0f * 57.295776f, 1.0f);
    }
    Weapon_Entity::shootingEnter(dt);
}

core::Vec3 Weapon_Entity_Disposable::projectileVelocity() const {
    // 0x1006B3F0: the offset is world-space, added before normalization.
    return core::normalize(bulletDir() + directionOffset_) * launchSpeed_;
}

}  // namespace rabbids
