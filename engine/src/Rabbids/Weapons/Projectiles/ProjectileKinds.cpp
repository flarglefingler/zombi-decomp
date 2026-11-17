#include "Rabbids/Weapons/Projectiles/ProjectileKinds.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"

// The code of the weapons' projectile classes (ProjectileKinds.h):
//   Projectile_Ray        launched at once on its paf record, flies, impacts, and makes the weapon's impact effect
//   Projectile_Arrow      the crossbow's bolt: its own flight (to the record) and its own impact (the break effect)
//   Projectile_Throwing   the reset of a thrown projectile's sound kit (the class has no other code of its own)
// Projectile_Bullet has no code: it is a Projectile_Ray with its own registration.
// Was: projectile_ray.cpp, projectile_arrow.cpp, projectile_throwing.cpp.
// Specified by docs/gameplay/firearms.md 4.3 and docs/gameplay/zombie_types.md 5.3.

namespace Rabbids {

namespace {

// The projectile's machine events (0x100144F0(event))
enum : i32 { kLaunch = 6, kFlight = 7 };

// The arrow's break effect: VFX_Explo_Arrow.obj (0x1004BD68..0x1004BF80)
constexpr u32 kArrowBreakEffectTemplate = 0x5800BAA4u;

// BodyPartRecord::flags (DamageInfo.h) of a head hit: the part number's bits (flags >> 3) and the head's part (6)
constexpr u32 kPartBitsMask = 0xFFF8u;
constexpr u32 kHeadPartBits = 0x30u;

// OBJ_CustomBitsSet bit of a thrown projectile (0x1004B280)
constexpr i32 kThrownCustomBit = 4;

// OBJ_MDFGet class of the sound kit (0x1004B280)
constexpr i32 kSoundKitClass = 0x16;

}  // namespace

Projectile_Ray::Projectile_Ray(const reflx::View& values, const char* className)
    : Projectile_Base(values.base("rabbids::Projectile_Base"), className) {
    // The fields 0x1004D190 registers
    Tuning tuning(values, kClassName);
    m_Trail_Sfx_Template = tuning.readKey("m_Trail_Sfx_Template");
    m_TimerPenetratingNextImpactBeforeDead = tuning.readFloat("m_TimerPenetratingNextImpactBeforeDead");
}

void Projectile_Ray::launchEnter() {
    // 0x1004CE40 (the bullet's vt+0x74, 0x1004C1F0, calls it)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    machine_.dispatch(kLaunch);  // 0x100144F0(6)
    penetrationTimer_ = 0.0f;    // +0x23C
    unreadTimer_ = 0.0f;         // +0x234
    speed_ = ai.MTH_FloatCurve(m_ProjectileSpeed_ByLifeTime, life_);
    const Gear::Vec3 banking = object->bankingGet();
    object->sightBankingSet(&dir_, &banking);

    if (OBJ* trailTemplate = m_Trail_Sfx_Template ? g_ai_EngineInterface->objectGet(m_Trail_Sfx_Template) : nullptr) {
        const Gear::Vec3 position = object->posGet();
        trail_ = ai.OBJ_DuplicatePosSet(trailTemplate, &position);

        // (an SFX_ParticuleAutoDestroy trail's 0x1011FDF0(0, 0): [I] the class is mirrored (SFX_ParticuleAutoDestroy);
        // the 0x1011FDF0(0, 0) call isn't made (the bullet has no trail template). docs/gameplay/gore.md 13,
        // package 1)
        ai.OBJ_ControlApplySet(trail_, 1);
        ai.OBJ_ControlRenderSet(trail_, 1);
    }
}

void Projectile_Ray::flightUpdate(f32 dt) {
    // 0x1004CB70 (the event's dt: the tick's)
#pragma clang fp contract(off)
    Projectile_Base::flightUpdate(dt);  // 0x10044860
    const Gear::Vec3 position = object->posGet();
    const Gear::Vec3 moved{dir_.x * speed_ * dt + position.x, dir_.y * speed_ * dt + position.y,
                           dir_.z * speed_ * dt + position.z};

    object->posSet(&moved);  // vt+0x1C
    if (trail_) trail_->posSet(&moved);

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

    if (reached &&
        (record_.order == 0 || f32(u32(record_.order)) * m_TimerPenetratingNextImpactBeforeDead <= penetrationTimer_)) {
        eventRecord({true, object, moved, dir_, speed_, life_, record_.order});
        machine_.dispatch(kFlight);  // 0x100144F0(7)
    }

    penetrationTimer_ = dt + penetrationTimer_;
}

void Projectile_Ray::impactEnter() {
    // 0x1004CD50
    if (effect_) {
        if (record_.entity || 0.0f < record_.distance || i32(record_.material) > -1)
            impact();  // 0x1004CFE0
        else
            end();  // vt+0x84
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
    const Gear::Vec3 position = record_.position;  // +0x1D0
    OBJ* effectObject = ai.OBJ_DuplicatePosSet(effect_, &position);
    Effect_Base* effect = effectObject ? instanceOf<Effect_Base>(effectObject) : nullptr;  // 0x10043F50

    if (!effect) return;

    // (an effect of class 0xAFDED677, the ones with a radius: its vt+0x7C, then vt+0x84 with the
    // distance flown; not the bullet's impact)
    // +0x74 from the template's instance (0x10043F50 of +0x104): [I] a template read on demand has
    // no instance (T37 (11)); its constructor's 0 (0x1003B609), which nothing else writes
    effect->pafFlag2C = 0;
    effect->apply({position.x - start_.x, position.y - start_.y, position.z - start_.z}, record_, m_AutoDeleteByEffect,
                  owner_, weaponType_, object, 0, true);  // vt+0x58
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

Projectile_Arrow::Projectile_Arrow(const reflx::View& values)
    : Projectile_Ray(values.base("rabbids::Projectile_Ray"), kClassName) {
    // 0x1004C020 registers the fields; Projectile_Arrow.obj overrides the 15 s default to 120 s.
    Tuning tuning(values, kClassName);
    m_Timer_BeforeDestroyAfterImpact = tuning.readFloat("m_Timer_BeforeDestroyAfterImpact");
    m_Break_AtZombiImpact = tuning.readBool("m_Break_AtZombiImpact");
}

void Projectile_Arrow::flightUpdate(f32 dt) {
    // 0x1004BA90. The base advances the life and speed curve. The arrow compares the distance
    // already travelled BEFORE moving this frame; at the hit it snaps to the paf position.
#pragma clang fp contract(off)
    Projectile_Base::flightUpdate(dt);
    const Gear::Vec3 position = object->posGet();
    const f32 dx = start_.x - position.x;
    const f32 dy = start_.y - position.y;
    const f32 dz = start_.z - position.z;

    travelled2_ = dx * dx + dy * dy + dz * dz;
    if (travelled2_ > distanceMax_ * distanceMax_) {
        machine_.dispatch(kFlight);
        return;
    }

    if (travelled2_ > record_.distance * record_.distance) {
        object->posSet(&record_.position);
        machine_.dispatch(kFlight);
        return;
    }

    const Gear::Vec3 moved{position.x + dir_.x * speed_ * dt, position.y + dir_.y * speed_ * dt,
                           position.z + dir_.z * speed_ * dt};
    object->posSet(&moved);
    if (trail_) trail_->posSet(&moved);
    eventRecord({false, object, moved, dir_, speed_, life_, record_.order, true});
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
            if (puppet && puppet->hatEjected() && (record_.part.flags & kPartBitsMask) == kHeadPartBits) breaks = false;
        } else if (zombie->jammer()) {
            // 0x1004BCB0: the jammer's teleport state (+0xCA8), not every jammer hit.
            breaks = zombie->jammerTeleporting();
        }
    }

    eventRecord({true, object, object->posGet(), dir_, speed_, life_, record_.order});
    impact();  // 0x1004CFE0: damage and the projectile reference in the paf
    if (!breaks) return;

    // 0x1004BD14: the arrow object's sound-kit item 0 plays only when the bolt breaks.
    if (soundKit_) g_AIFunctionTable->SND_Play(soundKit_, 0, object, -1);

    // 0x1004BD68..0x1004BF80: the break effect is VFX_Explo_Arrow.obj (0x5800BAA4)
    // for the shipped crossbow's projectile type. It is a visual object, not a pickable bolt.
    if (OBJ* breakTemplate = g_ai_EngineInterface->objectGet(kArrowBreakEffectTemplate)) {
        OBJ* breakEffect = g_AIFunctionTable->OBJ_DuplicatePosSet(breakTemplate, &record_.position);
        if (breakEffect) {
            if (record_.normal.x != 0 || record_.normal.y != 0 || record_.normal.z != 0) {
                const Gear::Vec3 sight = breakEffect->sightGet();
                breakEffect->bankingSightSet(&record_.normal, &sight);
            }

            g_AIFunctionTable->OBJ_ControlApplySet(breakEffect, 1);
            g_AIFunctionTable->OBJ_ControlRenderSet(breakEffect, 1);
        }
    }

    end();  // vt+0x84, 0x1004BA10
}

void Projectile_Throwing::throwingReset() {
    // 0x1004B280
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    ai.OBJ_CustomBitsSet(object, kThrownCustomBit, 0);
    kit_ = ai.OBJ_MDFGet(object, kSoundKitClass, 0);
    sounds_.init(object);   // 0x10039B30
    impacts_ = {{-1}, -1};  // 0x10039B10: untracked
}

}  // namespace Rabbids
