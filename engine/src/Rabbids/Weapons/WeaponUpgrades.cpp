#include "Rabbids/Weapons/WeaponUpgrades.h"

#include <cstdio>

#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

// A weapon's six upgrades ("perks") and what they change, in three parts:
//   - Weapon_Entity's perk bits and the pass that turns them into the weapon's runtime values (perkSet,
//     perkBitSet, perksPass);
//   - WeaponStats, a weapon's statistics as the texts the inventory and the workbench show (fire power, firing
//     speed, clip capacity, precision, and the scope's and the silencer's yes or no);
//   - WeaponPerkForUpdagrade, the weapon's m_MyWeaponPerk values read off its reflected data.
// Was: weapon_entity_perks.cpp, weapon_stats.cpp, weapon_perk_for_upgrade.cpp.
// Specified by docs/gameplay/workbench.md 2 and 4, docs/gameplay/inventory.md 9.4.

namespace Rabbids {

namespace {

// The perk index that means every perk (0x10054460, 0x10054CB0); the others are WeaponPerkForUpdagrade::Perk's
constexpr u32 kEveryPerk = 7;

// The weapon types whose fire power the statistics multiply by the projectiles of a shot (0x10054750): the three
// shotguns (docs/gameplay/firearms.md: the Remington 870 is type 2, the Benelli M4 0x10, the double-barrelled
// hunting shotgun 0xF)
constexpr i32 kWeaponTypePumpShotgun = 2;
constexpr i32 kWeaponTypeBenelli = 0x10;
constexpr i32 kWeaponTypeDoubleBarrelled = 0xF;

// The scope's and the silencer's statistics text (0x10054AC0): a StringStruct of the players list's menu bank
constexpr i32 kStatTextFile = 7;               // the menu bank's file
constexpr i32 kStatTextEntryAvailable = 0x2F;  // the weapon can have the perk, or the upgrade is forced
constexpr i32 kStatTextEntryMissing = 0x30;    // it can't, and the upgrade isn't forced

// What the firing speed's figure takes off the animation speed when the timer is below 0 (0x10054950's SUBSS,
// 0x10059530)
constexpr f32 kFiringSpeedFallbackOffset = 0.06f;

// The size of the buffer a figure is printed in (0x102FDCD0 into 0x20 characters)
constexpr size_t kFigureBufferSize = 0x20;

using Perks = WeaponPerkForUpdagrade;

}  // namespace

// rabbids::Weapon_Entity's perks (its m_MyWeaponPerk, rabbids::WeaponPerkForUpdagrade): the bits the
// workbench and the game player set (0x10054460, 0x100543C0) and the pass that turns them into the
// runtime values (0x10054F80). docs/gameplay/workbench.md 2.

void Weapon_Entity::perkSet(u32 perk, bool on) {
    // 0x10054460
    if (perk == kEveryPerk) {
        for (Perks::Entry& entry : m_MyWeaponPerk.perks) {
            if (entry.canHave != 0) entry.onWeapon = on;
        }
    } else if (perk < Perks::kPerks && m_MyWeaponPerk.perks[perk].canHave != 0) {
        m_MyWeaponPerk.perks[perk].onWeapon = on;
    }

    perksPass();
}

void Weapon_Entity::perkBitSet(u32 perk, bool on) {
    // 0x100543C0
    if (perk < Perks::kPerks) m_MyWeaponPerk.perks[perk].onWeapon = on;
    perksPass();
}

void Weapon_Entity::perksPass() {
    // 0x10054F80
    if (m_MyWeaponPerk.passActive(Perks::kFirePower)) {
        attackPrimary_.damageNormal = attackPrimary_.damageNormalPerk;  // +0x1D4 = +0x1D8
        penetratingPower_ = m_Projectile_PenetratingPowerPerk;  // +0x6B8 = +0x274
    } else {
        attackPrimary_.damageNormal = attackPrimary_.damageNormalCopy;  // +0x1D4 = +0x1EC
        penetratingPower_ = m_Projectile_PenetratingPower;  // +0x6B8 = +0x270
    }

    // +0x1B0 = +0x1B4 / +0x1E8
    attackPrimary_.shootAnimTimerBeforeSkip = m_MyWeaponPerk.passActive(Perks::kFiringSpeed)
                                                  ? attackPrimary_.shootAnimTimerBeforeSkipWithPerk
                                                  : attackPrimary_.shootAnimTimerBeforeSkipCopy;

    if (m_MyWeaponPerk.passActive(Perks::kPrecision)) {
        openingAngleIdle_ = m_Prescision_OpeningAngle_Idle_Perk;  // +0x5D0 = +0x294
        openingAngleMove_ = m_Prescision_OpeningAngle_Move_Perk;  // +0x5D4 = +0x29C
        crosshairFrameMax_ = m_Crosshair_FrameScaleMax_WithPerk;  // +0x600 = +0x230
        crosshairFrameMin_ = m_Crosshair_FrameScaleMin_WithPerk;  // +0x5FC = +0x22C
    } else {
        openingAngleIdle_ = m_Prescision_OpeningAngle_Idle;
        openingAngleMove_ = m_Prescision_OpeningAngle_Move;
        crosshairFrameMax_ = crosshairFrameScaleMax_;
        crosshairFrameMin_ = crosshairFrameScaleMin_;
    }

    // +0x4B0 = +0x258 / +0x254
    clipCapacity_ =
        m_MyWeaponPerk.passActive(Perks::kClipCapacity) ? m_Projectile_ClipCapacity_Perk : m_Projectile_ClipCapacity;

    // +0x286 m_DRC_HaveAimApplication = the scope can be had (+0x44C)
    m_DRC_HaveAimApplication = m_MyWeaponPerk.perks[Perks::kScope].canHave != 0;

    // The silencer: neither to have (+0x464) nor the upgrade forced: the shot's stimuli the data's
    // (0x1004FF40 into +0x694); else none (+0x69C, the count, 0)
    if (m_MyWeaponPerk.perks[Perks::kSilencer].canHave == 0 && !m_MyWeaponPerk.forceUpgrade)
        stimuliAtShootNow_ = m_ListStimulus_AtShoot;
    else
        stimuliAtShootNow_.clear();
}

// A weapon's statistics' texts (Weapon_Entity's 0x10054750, 0x10054950, 0x10054E40, 0x10054630,
// 0x10054AC0, 0x10059530). docs/gameplay/inventory.md 9.4, The weapons' statistics;
// docs/gameplay/workbench.md 4.
namespace {

std::string printed(const char* format, double value) {
    char buffer[kFigureBufferSize];
    std::snprintf(buffer, sizeof buffer, format, value);  // (0x102FDCD0 into 0x20 characters)
    return buffer;
}

std::string printedU(u32 value) {
    char buffer[kFigureBufferSize];
    std::snprintf(buffer, sizeof buffer, "%u", value);  // DAT_1031FA2C: "%u"
    return buffer;
}

// (FISTP with the control word's 0xC00: toward zero)
u32 truncatedU(f32 value) { return u32(i64(value)); }

}  // namespace

WeaponStats WeaponStats::read(const reflx::View& weapon) {
    WeaponStats stats;
    Tuning weaponTuning(weapon, "rabbids::Weapon_Entity");
    const reflx::View attack = weapon.structField("m_Attack_Primary");
    Tuning attackTuning(attack, "rabbids::AttackType");

    stats.shootAnimTimerBeforeSkip = attackTuning.readFloat("m_ShootAnimTimer_BeforeSkip");
    stats.shootAnimTimerBeforeSkipWithPerk = attackTuning.readFloat("m_ShootAnimTimer_BeforeSkip_WithPerk");
    stats.firingAnimationSpeed = attackTuning.readFloat("m_Firing_AnimationSpeed");
    stats.damageNormal = attackTuning.readFloat("m_Damage_Normal");
    stats.damageNormalPerk = attackTuning.readFloat("m_Damage_Normal_Perk");
    stats.weaponType = weaponTuning.readInt("m_WeaponType");
    stats.projectileCountByShot = u8(weaponTuning.readUint("m_ProjectileCount_ByShot"));
    stats.clipCapacity = weaponTuning.readUint("m_Projectile_ClipCapacity");
    stats.clipCapacityPerk = weaponTuning.readUint("m_Projectile_ClipCapacity_Perk");
    stats.openingAngleIdle = weaponTuning.readFloat("m_Prescision_OpeningAngle_Idle");
    stats.openingAngleIdlePerk = weaponTuning.readFloat("m_Prescision_OpeningAngle_Idle_Perk");
    stats.openingAngleMove = weaponTuning.readFloat("m_Prescision_OpeningAngle_Move");
    stats.openingAngleMovePerk = weaponTuning.readFloat("m_Prescision_OpeningAngle_Move_Perk");
    stats.perks = WeaponPerkForUpdagrade::read(weapon.structField("m_MyWeaponPerk"));

    return stats;
}

void WeaponStats::perkSet(u32 perk, bool on) {
    // 0x10054460: 7 every perk the weapon can have; 0..5 that one when it can have it
    if (perk == kEveryPerk) {
        for (Perks::Entry& entry : perks.perks) {
            if (entry.canHave != 0) entry.onWeapon = on;
        }

        return;
    }

    if (perk < Perks::kPerks && perks.perks[perk].canHave != 0) perks.perks[perk].onWeapon = on;
}

std::string WeaponStats::firePowerText() const {
    // 0x10054750: the fake name (+0x3E4: +0x3E8, the perk's +0x3EC); else the damage (the perk's
    // m_Damage_Normal_Perk), times the projectiles of a shot for the weapon types 0x10, 0xF and 2
    // (MULSS), truncated (FISTP with the control word's 0xC00) as "%u", kept in
    // m_FirePower_DisplayNameForWorkBench (+0x3D8)
    const bool on = perks.statActive(Perks::kFirePower);
    const Perks::FakeName& fake = perks.perks[Perks::kFirePower].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;

    f32 damage = on ? damageNormalPerk : damageNormal;
    if (weaponType == kWeaponTypeBenelli || weaponType == kWeaponTypeDoubleBarrelled ||
        weaponType == kWeaponTypePumpShotgun)
        damage = f32(projectileCountByShot) * damage;

    return printedU(truncatedU(damage));
}

std::string WeaponStats::firingSpeedText() const {
    // 0x10054950: the fake name (+0x400: +0x404, the perk's +0x408); else, with the perk,
    // m_ShootAnimTimer_BeforeSkip_WithPerk (below 0, m_Firing_AnimationSpeed − 0.06), without
    // it the timer (below 0, m_Firing_AnimationSpeed), as "%.2f" (+0x3F4)
    const bool on = perks.statActive(Perks::kFiringSpeed);
    const Perks::FakeName& fake = perks.perks[Perks::kFiringSpeed].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;

    f32 speed;
    if (on) {
        speed = shootAnimTimerBeforeSkipWithPerk;
        if (speed < 0.0f) speed = firingAnimationSpeed - kFiringSpeedFallbackOffset;  // (SUBSS)
    } else {
        speed = shootAnimTimerBeforeSkip;
        if (speed < 0.0f) speed = firingAnimationSpeed;
    }

    return printed("%.2f", double(speed));
}

std::string WeaponStats::precisionText() const {
    // 0x10054E40: the fake name (+0x438: +0x43C, the perk's +0x440); else the move's and the idle's
    // opening angles summed (the perk's with it), as "%.2f" (+0x42C)
    const bool on = perks.statActive(Perks::kPrecision);
    const Perks::FakeName& fake = perks.perks[Perks::kPrecision].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;

    const f32 openingAngle =
        on ? openingAngleMovePerk + openingAngleIdlePerk : openingAngleMove + openingAngleIdle;  // (ADDSS)

    return printed("%.2f", double(openingAngle));
}

std::string WeaponStats::capacityText() const {
    // 0x10054630: the fake name (+0x41C: +0x420, the perk's +0x424); else the clip's capacity (the
    // perk's m_Projectile_ClipCapacity_Perk) as "%u" (+0x410)
    const bool on = perks.statActive(Perks::kClipCapacity);
    const Perks::FakeName& fake = perks.perks[Perks::kClipCapacity].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;

    return printedU(on ? clipCapacityPerk : clipCapacity);
}

std::string WeaponStats::statText(u32 perk) const {
    // 0x10054AC0's jump table (0x10054C98)
    switch (perk) {
        case Perks::kFirePower:
            return firePowerText();
        case Perks::kFiringSpeed:
            return firingSpeedText();
        case Perks::kClipCapacity:
            return capacityText();
        case Perks::kPrecision:
            return precisionText();
        case Perks::kScope:
        case Perks::kSilencer: {
            // A StringStruct {the players list's menu bank (DAT_103952F4 +0x1000's first), file 7,
            // entry 0x30 when the weapon can't have it and the upgrade isn't forced, else 0x2F}
            // (0x100501D0, 0x10010D10)
            const PlayerManager* playerManager = PlayerManager::instance();
            StringStruct text;
            text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
            text.txtRank = kStatTextFile;
            text.txdRank =
                perks.perks[perk].canHave == 0 && !perks.forceUpgrade ? kStatTextEntryMissing : kStatTextEntryAvailable;
            text.subRank = 0;

            return text.text();
        }
        default:
            return "";  // (DAT_103191A0)
    }
}

std::string WeaponStats::perkText(u32 perk) const {
    // 0x10059530's jump table (0x100596F4: 0..4, any other " " (DAT_1031FA4C))
    if (perk > Perks::kScope) return " ";

    const Perks::FakeName& fake = perks.perks[perk].fake;
    if (fake.isActivate) return fake.bonusPerkName;  // (+0x3F0, +0x40C, +0x428, +0x444, +0x460)

    switch (perk) {
        case Perks::kFirePower:
            // (CVTDQ2PS of the count, MULSS, FISTP toward zero: every type, unlike 0x10054750)
            return printedU(truncatedU(f32(projectileCountByShot) * damageNormalPerk));
        case Perks::kFiringSpeed: {
            f32 speed = shootAnimTimerBeforeSkipWithPerk;
            if (speed < 0.0f)
                speed = shootAnimTimerBeforeSkip < 0.0f ? firingAnimationSpeed - kFiringSpeedFallbackOffset : 0.0f;

            return printed("%.2f", double(speed));  // (DAT_1031FA34: "%.2f")
        }
        case Perks::kClipCapacity:
            return printedU(clipCapacityPerk);
        case Perks::kPrecision:
            return printed("%.2f", double(openingAngleMovePerk + openingAngleIdlePerk));
        default:
            return "x2/x4";  // (DAT_1031FA40)
    }
}

// rabbids::WeaponPerkForUpdagrade, a weapon's m_MyWeaponPerk (0x1005A850). docs/gameplay/workbench.md 2.
namespace {

// Each perk's field names' middle part, in the perks' order
constexpr const char* kPerkNames[WeaponPerkForUpdagrade::kPerks] = {"FirePower", "FiringSpeed", "ClipCapacity",
                                                                    "Precision", "Scope",       "Silencer"};

}  // namespace

WeaponPerkForUpdagrade WeaponPerkForUpdagrade::read(const reflx::View& values) {
    WeaponPerkForUpdagrade result;
    Tuning tuning(values, "rabbids::WeaponPerkForUpdagrade");
    result.forceUpgrade = tuning.readBool("m_DEBUG_ForceUpgrade");
    for (u32 i = 0; i < kPerks; i++) {
        const std::string perkName(kPerkNames[i]);
        Entry& entry = result.perks[i];
        entry.canHave = tuning.readUint(("m_" + perkName + "_CanHave").c_str());
        entry.onWeapon = tuning.readBool(("m_PerkUpgrade_" + perkName + "_IsOnWeapon").c_str());
        if (i == kSilencer) continue;  // (no m_Silencer_NameFake)

        // rabbids::FakeName (0x1005A630)
        const reflx::View fake = values.structField("m_" + perkName + "_NameFake");
        entry.fake.isActivate = Tuning(fake, "rabbids::FakeName").readBool("m_IsActivate");
        entry.fake.originalName = fake.stringField("m_Original_Name").value_or("");
        entry.fake.withPerkName = fake.stringField("m_WithPerk_Name").value_or("");
        entry.fake.bonusPerkName = fake.stringField("m_BonusPerk_Name").value_or("");
    }

    return result;
}

bool WeaponPerkForUpdagrade::counts(u32 perk) const {
    // 0x10054CB0
    if (perk == kEveryPerk) {
        if (forceUpgrade) return true;
        for (u32 i = kFirePower; i <= kPrecision; i++) {
            if (perks[i].canHave == 0 || !perks[i].onWeapon) return false;
        }

        return perks[kScope].canHave != 0 && perks[kSilencer].canHave != 0;
    }

    if (perk > kSilencer) return false;

    // The jump table's cases: 0 and 1 end without the perk; 2 falls into 3 and 3 into 4
    for (u32 index = perk; index <= kSilencer; index++) {
        const Entry& entry = perks[index];
        if (index >= kScope) return entry.canHave != 0 || forceUpgrade;
        if (entry.canHave != 0) return entry.onWeapon || forceUpgrade;
        if (index <= kFiringSpeed) return false;
    }

    return false;
}

}  // namespace Rabbids
