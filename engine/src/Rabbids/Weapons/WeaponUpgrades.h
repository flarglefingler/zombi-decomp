#pragma once

#include <string>
#include <array>

#include "Gear/Types.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Gear/Math/Math.h"

// A weapon's upgrades, three small types:
//   WeaponPerkForUpdagrade  the weapon's six upgrades ("perks": fire power, firing speed, clip capacity, precision,
//                           scope, silencer): which it can have, which it has, their fake names;
//   WeaponStats             a weapon's statistics as the texts the inventory and the workbench show;
//   WeaponHandlingUpgrade   the recoil's factors of one handling level.
// Was: weapon_perk_for_upgrade.h, weapon_stats.h, weapon_handling_upgrade.h.
// Specified by docs/gameplay/workbench.md 2 and 4, docs/gameplay/inventory.md 9.4, docs/gameplay/firearms.md 7.5.

namespace Rabbids {

// rabbids::WeaponPerkForUpdagrade (hash 0x7C578117, 0x98 bytes, registration 0x1005A850): a
// weapon's six upgrades ("perks"), its m_MyWeaponPerk at +0x3D4. Per perk, whether the weapon can
// have it (m_<perk>_CanHave), whether it's on the weapon (m_PerkUpgrade_<perk>_IsOnWeapon, which
// the workbench and the game player's bits set: docs/gameplay/workbench.md) and a fake name
// (rabbids::FakeName, hash 0x9D325A18, 0x10 bytes, registration 0x1005A630) the statistics show in
// place of a figure; m_DEBUG_ForceUpgrade turns them all on. The perks' indices are the game
// player's bits' (0x10199E40) and the save's perkType: 0 fire power, 1 firing speed, 2 clip
// capacity, 3 precision, 4 scope, 5 silencer.
struct WeaponPerkForUpdagrade {
    enum Perk : u32 { kFirePower, kFiringSpeed, kClipCapacity, kPrecision, kScope, kSilencer, kPerks };

    // rabbids::FakeName (0x1005A630): +0 m_IsActivate, +4 m_Original_Name, +8 m_WithPerk_Name,
    // +0xC m_BonusPerk_Name
    struct FakeName {
        bool isActivate = false;
        std::string originalName;
        std::string withPerkName;
        std::string bonusPerkName;
    };

    struct Entry {
        u32 canHave = 0;        // m_<perk>_CanHave (an enum, 0 or 1 in the data)
        bool onWeapon = false;  // m_PerkUpgrade_<perk>_IsOnWeapon
        FakeName fake;          // m_<perk>_NameFake (none for the silencer)
    };

    bool forceUpgrade = false;           // +0x00 m_DEBUG_ForceUpgrade (WE+0x3D4)

    // +0x04.. fire power (+0x04 m_FirePower_DisplayNameForWorkBench, a text the statistics keep,
    // +0x08 can have, +0x0C on, +0x10 the fake name), +0x20.. firing speed, +0x3C.. clip capacity,
    // +0x58.. precision, +0x74.. scope, +0x90 / +0x94 the silencer's can have and on
    std::array<Entry, kPerks> perks;

    // From the struct the weapon holds (m_MyWeaponPerk's values over the class defaults)
    static WeaponPerkForUpdagrade read(const reflx::View& values);

    // The statistics' test (0x10054750, 0x10054950, 0x10054630, 0x10054E40): the perk can be had
    // and is on, or the upgrade is forced
    bool statActive(u32 perk) const { return (perks[perk].canHave != 0 && perks[perk].onWeapon) || forceUpgrade; }

    // The perks' pass's (0x10054F80, perks 0..3): the perk can be had, and is on or forced
    bool passActive(u32 perk) const { return perks[perk].canHave != 0 && (perks[perk].onWeapon || forceUpgrade); }

    // 0x10054CB0(perk): the perk counts. 0 and 1: can be had and (on, or forced); 2 and 3 the same,
    // but a weapon that can't have it answers for the next perk (the jump table's cases fall
    // through: 2 into 3, 3 into 4); 4 and 5: can be had, or forced; 7 (every perk): forced, or 0..3
    // can be had and are on and 4, 5 can be had; any other false. Only 1 has a caller (the shot's
    // animation speed, 0x1025E4C0)
    bool counts(u32 perk) const;
};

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
    f32 openingAngleIdle = 0;                  // +0x290 m_Prescision_OpeningAngle_Idle
    f32 openingAngleIdlePerk = 0;              // +0x294 m_Prescision_OpeningAngle_Idle_Perk
    f32 openingAngleMove = 0;                  // +0x298 m_Prescision_OpeningAngle_Move
    f32 openingAngleMovePerk = 0;              // +0x29C m_Prescision_OpeningAngle_Move_Perk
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

// rabbids::WeaponHandling_Upgrade (0x10 bytes; a weapon's m_HandlingUpgrade, +0x35C, one per handling
// level): the recoil's factors at that level, which the first-person puppet's IK reads for the
// weapon in hand (0x10079530, at +0x35C + level × 0x10). docs/gameplay/firearms.md 7.5.
struct WeaponHandlingUpgrade {
    f32 recoilVerticalOffsetFactor = 0;     // +0x0 m_RecoilVerticalOffsetFactor
    f32 recoilHorizontalOffsetFactor = 0;   // +0x4 m_RecoilHorizontalOffsetFactor
    f32 recoilShootGaugeFactor = 0;         // +0x8 m_RecoilShootGaugeFactor
    f32 recoilShootVerticalAnimFactor = 0;  // +0xC m_RecoilShootVerticalAnimFactor
};

}  // namespace Rabbids
