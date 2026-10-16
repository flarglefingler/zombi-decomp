#pragma once

#include <string>

#include "core/types.h"
#include "reflx/reflection.h"

// A weapon's four statistics as texts: rabbids::Weapon_Entity's 0x10054750 (the fire power),
// 0x10054950 (the firing speed), 0x10054E40 (the precision) and 0x10054630 (the clip's capacity),
// which the inventory's information formats into a weapon's description (0x101FA990). Each is its
// m_MyWeaponPerk's (rabbids::WeaponPerkForUpdagrade, +0x3D4) fake name when that's active, else a
// figure, the perk's when the perk is on the weapon (or forced, m_DEBUG_ForceUpgrade). Read off a
// weapon's reflected values here: the template's weapon instance the original makes (0x10169600)
// isn't (docs/deviations.md T71 (3)), and its init's copies (0x1004D570: the attack's +0x38 / +0x3C
// from m_ShootAnimTimer_BeforeSkip / m_Damage_Normal) leave those values; the player's perks
// (0x10059B80 -> 0x100543C0) the inventory sets over them (Inventory::templateWeaponStats).
// docs/gameplay/inventory.md 9.4.
namespace rabbids {

struct zd_WeaponStats {
    // m_Attack_Primary (rabbids::AttackType, +0x1B0)
    f32 shootAnimTimerBeforeSkip = 0;          // +0x1E8 (the init's copy of m_ShootAnimTimer_BeforeSkip)
    f32 shootAnimTimerBeforeSkipWithPerk = 0;  // +0x1B4 m_ShootAnimTimer_BeforeSkip_WithPerk
    f32 firingAnimationSpeed = 0;              // +0x1B8 m_Firing_AnimationSpeed
    f32 damageNormal = 0;                      // +0x1EC (the init's copy of m_Damage_Normal)
    f32 damageNormalPerk = 0;                  // +0x1D8 m_Damage_Normal_Perk
    i32 weaponType = 0;                        // +0x278 m_WeaponType
    u8 projectileCountByShot = 0;              // +0x268 m_ProjectileCount_ByShot
    u32 clipCapacity = 0;                      // +0x254 m_Projectile_ClipCapacity
    u32 clipCapacityPerk = 0;                  // +0x258 m_Projectile_ClipCapacity_Perk
    f32 openingAngleIdle = 0, openingAngleIdlePerk = 0;  // +0x290, +0x294
    f32 openingAngleMove = 0, openingAngleMovePerk = 0;  // +0x298, +0x29C
    // m_MyWeaponPerk
    bool forceUpgrade = false;  // +0x3D4 m_DEBUG_ForceUpgrade
    struct Perk {
        u32 canHave = 0;          // m_<perk>_CanHave
        bool onWeapon = false;    // m_PerkUpgrade_<perk>_IsOnWeapon
        bool fake = false;        // m_<perk>_NameFake (rabbids::FakeName): m_IsActivate
        std::string original;     // its m_Original_Name
        std::string withPerk;     // its m_WithPerk_Name
        // The perk applies: it can be had and it's on the weapon, or the upgrade is forced
        bool on(bool forced) const { return (canHave != 0 && onWeapon) || forced; }
    };
    Perk firePower;    // +0x3D8..: m_FirePower_*
    Perk firingSpeed;  // +0x3F4..: m_FiringSpeed_*
    Perk capacity;     // +0x410..: m_ClipCapacity_*
    Perk precision;    // +0x42C..: m_Precision_*

    // A Weapon_Entity's values (the registration 0x1005AD70's fields)
    static zd_WeaponStats read(const reflx::View& weapon);

    std::string firePowerText() const;    // 0x10054750
    std::string firingSpeedText() const;  // 0x10054950
    std::string precisionText() const;    // 0x10054E40
    std::string capacityText() const;     // 0x10054630
};

}  // namespace rabbids
