#pragma once

#include <array>
#include <string>

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::WeaponPerkForUpdagrade (hash 0x7C578117, 0x98 bytes, registration 0x1005A850): a
// weapon's six upgrades ("perks"), its m_MyWeaponPerk at +0x3D4. Per perk, whether the weapon can
// have it (m_<perk>_CanHave), whether it's on the weapon (m_PerkUpgrade_<perk>_IsOnWeapon, which
// the workbench and the game player's bits set: docs/gameplay/workbench.md) and a fake name
// (rabbids::FakeName, hash 0x9D325A18, 0x10 bytes, registration 0x1005A630) the statistics show in
// place of a figure; m_DEBUG_ForceUpgrade turns them all on. The perks' indices are the game
// player's bits' (0x10199E40) and the save's perkType: 0 fire power, 1 firing speed, 2 clip
// capacity, 3 precision, 4 scope, 5 silencer.
namespace Rabbids {

struct WeaponPerkForUpdagrade {
    enum Perk : u32 { kFirePower, kFiringSpeed, kClipCapacity, kPrecision, kScope, kSilencer, kPerks };

    // rabbids::FakeName (0x1005A630): +0 m_IsActivate, +4 m_Original_Name, +8 m_WithPerk_Name,
    // +0xC m_BonusPerk_Name
    struct FakeName {
        bool isActivate = false;
        std::string originalName, withPerkName, bonusPerkName;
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

}  // namespace Rabbids
