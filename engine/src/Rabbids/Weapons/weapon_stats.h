#pragma once

#include <string>

#include "Gear/Core/Types.h"
#include "Rabbids/Weapons/weapon_perk_for_upgrade.h"
#include "Rabbids/Reflection/Reflection.h"

// A weapon's statistics as texts: rabbids::Weapon_Entity's 0x10054750 (the fire power),
// 0x10054950 (the firing speed), 0x10054E40 (the precision) and 0x10054630 (the clip's capacity),
// which the inventory's information formats into a weapon's description (0x101FA990), with their
// dispatcher by perk 0x10054AC0 (the scope's and the silencer's a yes or no) and the figures with
// the perk 0x10059530, which the workbench shows beside them (0x10220200). Each is its
// m_MyWeaponPerk's (rabbids::WeaponPerkForUpdagrade, +0x3D4) fake name when that's active, else a
// figure, the perk's when the perk is on the weapon (or forced, m_DEBUG_ForceUpgrade). Read off a
// weapon's reflected values here: the template's weapon instance the original makes (0x10169600)
// and the kit's weapons' own instances the workbench lists aren't (docs/deviations.md T71 (3)), and
// their init's copies (0x1004D570: the attack's +0x38 / +0x3C from m_ShootAnimTimer_BeforeSkip /
// m_Damage_Normal) leave those values; the perks' bits are the game player's, which those instances
// are kept at (0x10059B80 -> 0x100543C0, 0x10199E40, the workbench's 0x1021FA00; Inventory::
// templateWeaponStats, Rabbids/UserInterface/GamePad/Workbench). docs/gameplay/inventory.md 9.4,
// docs/gameplay/workbench.md 4.
namespace rabbids {

struct WeaponStats {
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
    WeaponPerkForUpdagrade perks;              // +0x3D4 m_MyWeaponPerk

    // A Weapon_Entity's values (the registration 0x1005AD70's fields)
    static WeaponStats read(const reflx::View& weapon);

    // 0x10054460(perk, on) as far as the statistics go: the perk's bit (WE+0x3E0, +0x3FC, +0x418,
    // +0x434, +0x450, +0x468) set when the weapon can have it, 7 every one it can have; the pass
    // (0x10054F80) changes none of the values the texts read
    void perkSet(u32 perk, bool on);

    // 0x100545C0: the weapon can have the perk (its m_<perk>_CanHave); any other index true
    bool canHave(u32 perk) const {
        return perk < WeaponPerkForUpdagrade::kPerks ? perks.perks[perk].canHave != 0 : true;
    }

    std::string firePowerText() const;    // 0x10054750
    std::string firingSpeedText() const;  // 0x10054950
    std::string precisionText() const;    // 0x10054E40
    std::string capacityText() const;     // 0x10054630

    // 0x10054AC0(perk): 0 the fire power, 1 the firing speed, 2 the capacity, 3 the precision (the
    // four above); 4 the scope and 5 the silencer: the players list's menu bank, file 7, entry 0x2F
    // when the weapon can have it (or forced), else 0x30; any other ""
    std::string statText(u32 perk) const;

    // 0x10059530(perk): the figure with the perk, whatever the weapon's bits: 0 the projectiles of a
    // shot times m_Damage_Normal_Perk (every type), truncated, "%u"; 1 m_ShootAnimTimer_BeforeSkip_
    // WithPerk, below 0 m_Firing_AnimationSpeed − 0.06 when the init's timer is below 0, else 0,
    // "%.2f"; 2 m_Projectile_ClipCapacity_Perk, "%u"; 3 the move's and the idle's perk angles
    // summed, "%.2f"; 4 "x2/x4"; each its fake name's m_BonusPerk_Name when that's active; any
    // other " "
    std::string perkText(u32 perk) const;
};

}  // namespace rabbids
