#pragma once

#include "abi/handles.h"
#include "reflx/reflection.h"

// rabbids::AttackType (a struct field of the weapons: Weapon_Entity's m_Attack_Primary at +0x1B0,
// Weapon_Entity_HandToHand's m_Attack_Push at +0x6F8; registration 0x1004D5C0): what one attack
// does. A shot takes the weapon's attack of its index (vt+0x110) into +0x570. docs/gameplay/
// melee.md 2.2.
namespace rabbids {

struct AttackType {
    AttackType() = default;
    explicit AttackType(const reflx::View& values);

    f32 shootAnimTimerBeforeSkip = 0;  // +0 m_ShootAnimTimer_BeforeSkip (< 0: the shot lasts the weapon puppet's action)
    f32 reloadingDuration = 0;         // +0xC m_Reloading_Duration (the reload's start and its state 0xE write it)
    f32 reloadingAnimationSpeed = 1;   // +0x10 m_Reloading_AnimationSpeed (the reload's start writes it)
    f32 chargingDuration = 0;          // +0x14 m_Charging_Duration
    bool shootIsContinue = false;      // +0x18 m_ShootIsContinue
    zd_MTH_tt_Curve* damageCoefByDistance = nullptr;  // +0x1C m_Damage_CoefByDistance (a curve reference, 8 bytes)
    f32 damageNormal = 0;             // +0x24 m_Damage_Normal
    f32 damageNormalPerk = 0;          // +0x28 m_Damage_Normal_Perk
    f32 penetrationReduction = 0;      // +0x2C m_Damage_PenetrationPercentReductionAfterFirst
    f32 physicsImpulse = 0;            // +0x30 m_PhysicsImpulse
};

}  // namespace rabbids
