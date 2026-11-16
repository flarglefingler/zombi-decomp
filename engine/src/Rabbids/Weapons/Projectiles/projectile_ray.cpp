#include "Rabbids/Weapons/Projectiles/projectile_ray.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Weapons/Projectiles/effect_base.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

namespace {
enum : i32 { kLaunch = 6, kFlight = 7 };
}

Projectile_Ray::Projectile_Ray(const reflx::View& values, const char* className)
    : Projectile_Base(values.base("rabbids::Projectile_Base"), className) {
    // The fields 0x1004D190 registers
    Tuning t(values, kClassName);
    m_Trail_Sfx_Template = t.key("m_Trail_Sfx_Template");
    m_TimerPenetratingNextImpactBeforeDead = t.f("m_TimerPenetratingNextImpactBeforeDead");
}

void Projectile_Ray::launchEnter() {
    // 0x1004CE40 (the bullet's vt+0x74, 0x1004C1F0, calls it)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    machine_.dispatch(kLaunch);  // 0x100144F0(6)
    timer_ = 0.0f;               // +0x23C
    timer234_ = 0.0f;            // +0x234
    speed_ = ai.MTH_FloatCurve(m_ProjectileSpeed_ByLifeTime, life_);
    const Gear::Vec3 banking = object->bankingGet();
    object->sightBankingSet(&dir_, &banking);
    if (OBJ* tpl = m_Trail_Sfx_Template ? g_ai_EngineInterface->objectGet(m_Trail_Sfx_Template) : nullptr) {
        const Gear::Vec3 p = object->posGet();
        trail_ = ai.OBJ_DuplicatePosSet(tpl, &p);

        // (an SFX_ParticuleAutoDestroy trail's 0x1011FDF0(0, 0): [I] that class isn't mirrored yet,
        // docs/gameplay/gore.md 13, package 1; the bullet has no trail template)
        ai.OBJ_ControlApplySet(trail_, 1);
        ai.OBJ_ControlRenderSet(trail_, 1);
    }
}

void Projectile_Ray::flightUpdate(f32 dt) {
    // 0x1004CB70 (the event's dt: the tick's)
#pragma clang fp contract(off)
    Projectile_Base::flightUpdate(dt);  // 0x10044860
    const Gear::Vec3 p = object->posGet();
    const Gear::Vec3 q{dir_.x * speed_ * dt + p.x, dir_.y * speed_ * dt + p.y, dir_.z * speed_ * dt + p.z};
    object->posSet(&q);  // vt+0x1C
    if (trail_) trail_->posSet(&q);

    // A real record (an entity, a distance above 0, a material ≥ 0 as a signed word), or else the
    // flight's squared length (+0x144, accumulated here) past the damage curve's reach squared or
    // the record's distance squared; and the order 0 or order (unsigned) × the penetration's timer
    // ≤ the timer
    bool reached = record_.entity != nullptr || 0.0f < record_.distance || i32(record_.material) >= 0;
    if (!reached) {
        const f32 step = dt * speed_;
        travelled2_ = step * step + travelled2_;
        reached = distanceMax_ * distanceMax_ < travelled2_ || record_.distance * record_.distance < travelled2_;
    }

    if (reached && (record_.order == 0 || f32(u32(record_.order)) * m_TimerPenetratingNextImpactBeforeDead <= timer_)) {
        eventRecord({true, object, q, dir_, speed_, life_, record_.order});
        machine_.dispatch(kFlight);  // 0x100144F0(7)
    }

    timer_ = dt + timer_;
}

void Projectile_Ray::impactEnter() {
    // 0x1004CD50
    if (effect_) {
        if (record_.entity || 0.0f < record_.distance || i32(record_.material) > -1)
            impact();  // 0x1004CFE0
        else
            end();     // vt+0x84
    } else {
        end();
    }

    // (with a sound kit, +0x94: its item 2 into its list; [I] the bullet has none)
    if (trail_) {
        g_AIFunctionTable->OBJ_DestroyRequest(trail_);
        trail_ = nullptr;
    }
}

void Projectile_Ray::impact() {
    // 0x1004CFE0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 pos = record_.position;  // +0x1D0
    OBJ* o = ai.OBJ_DuplicatePosSet(effect_, &pos);
    Effect_Base* fx = o ? instanceOf<Effect_Base>(o) : nullptr;  // 0x10043F50

    if (!fx) return;

    // (an effect of class 0xAFDED677, the ones with a radius: its vt+0x7C, then vt+0x84 with the
    // distance flown; not the bullet's impact)
    // +0x74 from the template's instance (0x10043F50 of +0x104): [I] a template read on demand has
    // no instance (T37 (11)); its constructor's 0 (0x1003B609), which nothing else writes
    fx->pafFlag2C = 0;
    fx->apply({pos.x - start_.x, pos.y - start_.y, pos.z - start_.z}, record_, m_AutoDeleteByEffect, owner_,
              weaponType_, object, 0, true);  // vt+0x58
}

void Projectile_Ray::end() {
    // 0x1004BA10: the projectile, then its trail, destroyed (OBJ_DestroyRequest)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_DestroyRequest(object);
    if (trail_) {
        ai.OBJ_DestroyRequest(trail_);
        trail_ = nullptr;
    }
}

}  // namespace Rabbids
