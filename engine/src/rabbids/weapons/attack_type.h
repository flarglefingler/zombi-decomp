#pragma once

#include "abi/handles.h"
#include "rabbids/reflx/reflection.h"

// rabbids::AttackType (a struct field of the weapons: Weapon_Entity's m_Attack_Primary at +0x1B0,
// Weapon_Entity_HandToHand's m_Attack_Push at +0x6F8; registration 0x1004D5C0, 0x48 bytes): what one
// attack does. A shot takes the weapon's attack of its index (vt+0x110) into +0x570. docs/gameplay/
// melee.md 2.2.
namespace rabbids {

struct AttackType {
    AttackType() = default;
    explicit AttackType(const reflx::View& values);

    // 0x1004D570 (the weapon's init, once: +0x44): the copies of the firing speed (+0x34), the timer
    // (+0x38) and the damage (+0x3C), which the perks' pass puts back without the perks (0x10054F80),
    // and the critical's bonus (+0x40, the weapon's criticalBonus_) 0
    void copiesKeep() {
        if (copied) return;
        firingAnimationSpeedCopy = firingAnimationSpeed;
        damageNormalCopy = damageNormal;
        shootAnimTimerBeforeSkipCopy = shootAnimTimerBeforeSkip;
        copied = true;
    }

    // +0 m_ShootAnimTimer_BeforeSkip (< 0: the shot lasts the weapon puppet's action)
    f32 shootAnimTimerBeforeSkip = 0;
    f32 shootAnimTimerBeforeSkipWithPerk = 0;  // +4 m_ShootAnimTimer_BeforeSkip_WithPerk
    f32 firingAnimationSpeed = 0;      // +8 m_Firing_AnimationSpeed (the shot's speed with the firing speed perk)
    f32 reloadingDuration = 0;         // +0xC m_Reloading_Duration (the reload's start and its state 0xE write it)
    f32 reloadingAnimationSpeed = 1;   // +0x10 m_Reloading_AnimationSpeed (the reload's start writes it)
    f32 chargingDuration = 0;          // +0x14 m_Charging_Duration
    bool shootIsContinue = false;      // +0x18 m_ShootIsContinue
    zd_MTH_tt_Curve* damageCoefByDistance = nullptr;  // +0x1C m_Damage_CoefByDistance (a curve reference, 8 bytes)
    f32 damageNormal = 0;             // +0x24 m_Damage_Normal (the perks' pass writes it)
    f32 damageNormalPerk = 0;          // +0x28 m_Damage_Normal_Perk
    f32 penetrationReduction = 0;      // +0x2C m_Damage_PenetrationPercentReductionAfterFirst
    f32 physicsImpulse = 0;            // +0x30 m_PhysicsImpulse
    f32 firingAnimationSpeedCopy = 0;  // +0x34 (0x1004D570)
    f32 shootAnimTimerBeforeSkipCopy = 0;  // +0x38
    f32 damageNormalCopy = 0;          // +0x3C
    bool copied = false;               // +0x44
};

}  // namespace rabbids
