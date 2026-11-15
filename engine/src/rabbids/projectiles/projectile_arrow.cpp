#include "rabbids/projectiles/projectile_arrow.h"

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

Projectile_Arrow::Projectile_Arrow(const reflx::View& values)
    : Projectile_Ray(values.base("rabbids::Projectile_Ray"), kClassName) {
    // 0x1004C020 registers the fields; Projectile_Arrow.obj overrides the 15 s default to 120 s.
    Tuning t(values, kClassName);
    destroyAfterImpact_ = t.f("m_Timer_BeforeDestroyAfterImpact");
    breakAtZombie_ = t.b("m_Break_AtZombiImpact");
}

void Projectile_Arrow::flightUpdate(f32 dt) {
    // 0x1004BA90. The base advances the life and speed curve. The arrow compares the distance
    // already travelled BEFORE moving this frame; at the hit it snaps to the paf position.
#pragma clang fp contract(off)
    Projectile_Base::flightUpdate(dt);
    const core::Vec3 p = object->zd_PosGet();
    const f32 dx = start_.x - p.x, dy = start_.y - p.y, dz = start_.z - p.z;
    travelled2_ = dx * dx + dy * dy + dz * dz;
    if (travelled2_ > distanceMax_ * distanceMax_) {
        machine_.dispatch(7);
        return;
    }

    if (travelled2_ > record_.distance * record_.distance) {
        object->zd_PosSet(&record_.position);
        machine_.dispatch(7);
        return;
    }

    const core::Vec3 q{p.x + dir_.x * speed_ * dt, p.y + dir_.y * speed_ * dt, p.z + dir_.z * speed_ * dt};
    object->zd_PosSet(&q);
    if (trail_) trail_->zd_PosSet(&q);
    zd_EventRecord({false, object, q, dir_, speed_, life_, record_.order, true});
}

void Projectile_Arrow::impactEnter() {
    // 0x1004BC40: a regular zombie retains the arrow after the impact/paf; world, prop and
    // non-zombie hits break it. Armoured and teleporting jammer zombies break it too, except
    // a head hit after their helmet has been ejected. The reflected +0x4B4 break flag is read
    // by the zombie's attachment path (0x10260BAF), not by this impact decision.
    bool breaks = true;
    if (auto* zombie = dynamic_cast<BunnyActor*>(record_.entity)) {
        breaks = false;
        if (zombie->armoured() != 0) {
            breaks = true;
            auto* puppet = dynamic_cast<BunnyPuppet*>(zombie->puppet());
            if (puppet && puppet->hatEjected() && (record_.part.flags & 0xFFF8u) == 0x30u) breaks = false;
        } else if (zombie->jammer()) {
            // 0x1004BCB0: the jammer's teleport state (+0xCA8), not every jammer hit.
            breaks = zombie->jammerTeleporting();
        }
    }

    zd_EventRecord({true, object, object->zd_PosGet(), dir_, speed_, life_, record_.order});
    impact();  // 0x1004CFE0: damage and the projectile reference in the paf
    if (!breaks) return;

    // 0x1004BD14: the arrow object's sound-kit item 0 plays only when the bolt breaks.
    if (soundKit_) g_AIFunctionTable->SND_Play(soundKit_, 0, object, -1);

    // 0x1004BD68..0x1004BF80: the break effect is VFX_Explo_Arrow.obj (0x5800BAA4)
    // for the shipped crossbow's projectile type. It is a visual object, not a pickable bolt.
    if (zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(0x5800BAA4u)) {
        zd_OBJ* fx = g_AIFunctionTable->OBJ_DuplicatePosSet(tpl, &record_.position);
        if (fx) {
            if (record_.normal.x != 0 || record_.normal.y != 0 || record_.normal.z != 0) {
                const core::Vec3 sight = fx->zd_SightGet();
                fx->zd_BankingSightSet(&record_.normal, &sight);
            }

            g_AIFunctionTable->OBJ_ControlApplySet(fx, 1);
            g_AIFunctionTable->OBJ_ControlRenderSet(fx, 1);
        }
    }

    end();  // vt+0x84, 0x1004BA10
}

}  // namespace rabbids
