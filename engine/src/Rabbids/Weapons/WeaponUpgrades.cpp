#include "Rabbids/Weapons/WeaponUpgrades.h"

#include <cstdio>

#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Reflection/Reflection.h"

// WeaponUpgrades (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   weapon_entity_perks.cpp                       (no class of its own)
//   weapon_stats.cpp                              (no class of its own)
//   weapon_perk_for_upgrade.cpp                   (no class of its own)

namespace Rabbids {

// rabbids::Weapon_Entity's perks (its m_MyWeaponPerk, rabbids::WeaponPerkForUpdagrade): the bits the
// workbench and the game player set (0x10054460, 0x100543C0) and the pass that turns them into the
// runtime values (0x10054F80). docs/gameplay/workbench.md 2.
namespace {
using P = WeaponPerkForUpdagrade;
}  // namespace

void Weapon_Entity::perkSet(u32 perk, bool on) {
    // 0x10054460
    if (perk == 7) {
        for (P::Entry& e : m_MyWeaponPerk.perks)
            if (e.canHave != 0) e.onWeapon = on;
    } else if (perk < P::kPerks && m_MyWeaponPerk.perks[perk].canHave != 0) {
        m_MyWeaponPerk.perks[perk].onWeapon = on;
    }

    perksPass();
}

void Weapon_Entity::perkBitSet(u32 perk, bool on) {
    // 0x100543C0
    if (perk < P::kPerks) m_MyWeaponPerk.perks[perk].onWeapon = on;
    perksPass();
}

void Weapon_Entity::perksPass() {
    // 0x10054F80
    if (m_MyWeaponPerk.passActive(P::kFirePower)) {
        attackPrimary_.damageNormal = attackPrimary_.damageNormalPerk;  // +0x1D4 = +0x1D8
        penetratingPower_ = m_Projectile_PenetratingPowerPerk;                  // +0x6B8 = +0x274
    } else {
        attackPrimary_.damageNormal = attackPrimary_.damageNormalCopy;  // +0x1D4 = +0x1EC
        penetratingPower_ = m_Projectile_PenetratingPower;                      // +0x6B8 = +0x270
    }

    // +0x1B0 = +0x1B4 / +0x1E8
    attackPrimary_.shootAnimTimerBeforeSkip = m_MyWeaponPerk.passActive(P::kFiringSpeed)
                                                  ? attackPrimary_.shootAnimTimerBeforeSkipWithPerk
                                                  : attackPrimary_.shootAnimTimerBeforeSkipCopy;
    if (m_MyWeaponPerk.passActive(P::kPrecision)) {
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
        m_MyWeaponPerk.passActive(P::kClipCapacity) ? m_Projectile_ClipCapacity_Perk : m_Projectile_ClipCapacity;

    // +0x286 m_DRC_HaveAimApplication = the scope can be had (+0x44C)
    m_DRC_HaveAimApplication = m_MyWeaponPerk.perks[P::kScope].canHave != 0;

    // The silencer: neither to have (+0x464) nor the upgrade forced: the shot's stimuli the data's
    // (0x1004FF40 into +0x694); else none (+0x69C, the count, 0)
    if (m_MyWeaponPerk.perks[P::kSilencer].canHave == 0 && !m_MyWeaponPerk.forceUpgrade)
        stimuliAtShootNow_ = m_ListStimulus_AtShoot;
    else
        stimuliAtShootNow_.clear();
}

// A weapon's statistics' texts (Weapon_Entity's 0x10054750, 0x10054950, 0x10054E40, 0x10054630,
// 0x10054AC0, 0x10059530). docs/gameplay/inventory.md 9.4, The weapons' statistics;
// docs/gameplay/workbench.md 4.
namespace {

std::string printed(const char* format, double value) {
    char buf[0x20];
    std::snprintf(buf, sizeof buf, format, value);  // (0x102FDCD0 into 0x20 characters)
    return buf;
}

std::string printedU(u32 value) {
    char buf[0x20];
    std::snprintf(buf, sizeof buf, "%u", value);  // DAT_1031FA2C: "%u"
    return buf;
}

// (FISTP with the control word's 0xC00: toward zero)
u32 truncatedU(f32 v) { return u32(i64(v)); }

}  // namespace

WeaponStats WeaponStats::read(const reflx::View& weapon) {
    WeaponStats s;
    Tuning t(weapon, "rabbids::Weapon_Entity");
    const reflx::View attack = weapon.structField("m_Attack_Primary");
    Tuning a(attack, "rabbids::AttackType");

    s.shootAnimTimerBeforeSkip = a.f("m_ShootAnimTimer_BeforeSkip");
    s.shootAnimTimerBeforeSkipWithPerk = a.f("m_ShootAnimTimer_BeforeSkip_WithPerk");
    s.firingAnimationSpeed = a.f("m_Firing_AnimationSpeed");
    s.damageNormal = a.f("m_Damage_Normal");
    s.damageNormalPerk = a.f("m_Damage_Normal_Perk");
    s.weaponType = t.i("m_WeaponType");
    s.projectileCountByShot = u8(t.u("m_ProjectileCount_ByShot"));
    s.clipCapacity = t.u("m_Projectile_ClipCapacity");
    s.clipCapacityPerk = t.u("m_Projectile_ClipCapacity_Perk");
    s.openingAngleIdle = t.f("m_Prescision_OpeningAngle_Idle");
    s.openingAngleIdlePerk = t.f("m_Prescision_OpeningAngle_Idle_Perk");
    s.openingAngleMove = t.f("m_Prescision_OpeningAngle_Move");
    s.openingAngleMovePerk = t.f("m_Prescision_OpeningAngle_Move_Perk");
    s.perks = WeaponPerkForUpdagrade::read(weapon.structField("m_MyWeaponPerk"));

    return s;
}

void WeaponStats::perkSet(u32 perk, bool on) {
    // 0x10054460: 7 every perk the weapon can have; 0..5 that one when it can have it
    if (perk == 7) {
        for (P::Entry& e : perks.perks)
            if (e.canHave != 0) e.onWeapon = on;
        return;
    }

    if (perk < P::kPerks && perks.perks[perk].canHave != 0) perks.perks[perk].onWeapon = on;
}

std::string WeaponStats::firePowerText() const {
    // 0x10054750: the fake name (+0x3E4: +0x3E8, the perk's +0x3EC); else the damage (the perk's
    // m_Damage_Normal_Perk), times the projectiles of a shot for the weapon types 0x10, 0xF and 2
    // (MULSS), truncated (FISTP with the control word's 0xC00) as "%u", kept in
    // m_FirePower_DisplayNameForWorkBench (+0x3D8)
    const bool on = perks.statActive(P::kFirePower);
    const P::FakeName& fake = perks.perks[P::kFirePower].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;
    f32 v = on ? damageNormalPerk : damageNormal;
    if (weaponType == 0x10 || weaponType == 0xF || weaponType == 2) v = f32(projectileCountByShot) * v;

    return printedU(truncatedU(v));
}

std::string WeaponStats::firingSpeedText() const {
    // 0x10054950: the fake name (+0x400: +0x404, the perk's +0x408); else, with the perk,
    // m_ShootAnimTimer_BeforeSkip_WithPerk (below 0, m_Firing_AnimationSpeed − 0.06), without
    // it the timer (below 0, m_Firing_AnimationSpeed), as "%.2f" (+0x3F4)
    const bool on = perks.statActive(P::kFiringSpeed);
    const P::FakeName& fake = perks.perks[P::kFiringSpeed].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;
    f32 v;
    if (on) {
        v = shootAnimTimerBeforeSkipWithPerk;
        if (v < 0.0f) v = firingAnimationSpeed - 0.06f;  // (SUBSS)
    } else {
        v = shootAnimTimerBeforeSkip;
        if (v < 0.0f) v = firingAnimationSpeed;
    }

    return printed("%.2f", double(v));
}

std::string WeaponStats::precisionText() const {
    // 0x10054E40: the fake name (+0x438: +0x43C, the perk's +0x440); else the move's and the idle's
    // opening angles summed (the perk's with it), as "%.2f" (+0x42C)
    const bool on = perks.statActive(P::kPrecision);
    const P::FakeName& fake = perks.perks[P::kPrecision].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;
    const f32 v = on ? openingAngleMovePerk + openingAngleIdlePerk : openingAngleMove + openingAngleIdle;  // (ADDSS)

    return printed("%.2f", double(v));
}

std::string WeaponStats::capacityText() const {
    // 0x10054630: the fake name (+0x41C: +0x420, the perk's +0x424); else the clip's capacity (the
    // perk's m_Projectile_ClipCapacity_Perk) as "%u" (+0x410)
    const bool on = perks.statActive(P::kClipCapacity);
    const P::FakeName& fake = perks.perks[P::kClipCapacity].fake;
    if (fake.isActivate) return on ? fake.withPerkName : fake.originalName;

    return printedU(on ? clipCapacityPerk : clipCapacity);
}

std::string WeaponStats::statText(u32 perk) const {
    // 0x10054AC0's jump table (0x10054C98)
    switch (perk) {
        case P::kFirePower:
            return firePowerText();
        case P::kFiringSpeed:
            return firingSpeedText();
        case P::kClipCapacity:
            return capacityText();
        case P::kPrecision:
            return precisionText();
        case P::kScope:
        case P::kSilencer: {
            // A StringStruct {the players list's menu bank (DAT_103952F4 +0x1000's first), file 7,
            // entry 0x30 when the weapon can't have it and the upgrade isn't forced, else 0x2F}
            // (0x100501D0, 0x10010D10)
            const PlayerManager* pm = PlayerManager::instance();
            StringStruct s;
            s.owner = pm ? pm->localizationMenuBank() : 0;
            s.txtRank = 7;
            s.txdRank = perks.perks[perk].canHave == 0 && !perks.forceUpgrade ? 0x30 : 0x2F;
            s.subRank = 0;

            return s.text();
        }
        default:
            return "";  // (DAT_103191A0)
    }
}

std::string WeaponStats::perkText(u32 perk) const {
    // 0x10059530's jump table (0x100596F4: 0..4, any other " " (DAT_1031FA4C))
    if (perk > P::kScope) return " ";
    const P::FakeName& fake = perks.perks[perk].fake;
    if (fake.isActivate) return fake.bonusPerkName;  // (+0x3F0, +0x40C, +0x428, +0x444, +0x460)
    switch (perk) {
        case P::kFirePower:
            // (CVTDQ2PS of the count, MULSS, FISTP toward zero: every type, unlike 0x10054750)
            return printedU(truncatedU(f32(projectileCountByShot) * damageNormalPerk));
        case P::kFiringSpeed: {
            f32 v = shootAnimTimerBeforeSkipWithPerk;
            if (v < 0.0f) v = shootAnimTimerBeforeSkip < 0.0f ? firingAnimationSpeed - 0.06f : 0.0f;
            return printed("%.2f", double(v));  // (DAT_1031FA34: "%.2f")
        }
        case P::kClipCapacity:
            return printedU(clipCapacityPerk);
        case P::kPrecision:
            return printed("%.2f", double(openingAngleMovePerk + openingAngleIdlePerk));
        default:
            return "x2/x4";  // (DAT_1031FA40)
    }
}

// rabbids::WeaponPerkForUpdagrade, a weapon's m_MyWeaponPerk (0x1005A850). docs/gameplay/workbench.md 2.
namespace {

// Each perk's field names' middle part, in the perks' order
constexpr const char* kNames[WeaponPerkForUpdagrade::kPerks] = {"FirePower", "FiringSpeed", "ClipCapacity",
                                                                "Precision", "Scope",       "Silencer"};

}  // namespace

WeaponPerkForUpdagrade WeaponPerkForUpdagrade::read(const reflx::View& values) {
    WeaponPerkForUpdagrade w;
    Tuning t(values, "rabbids::WeaponPerkForUpdagrade");
    w.forceUpgrade = t.b("m_DEBUG_ForceUpgrade");
    for (u32 i = 0; i < kPerks; i++) {
        const std::string n(kNames[i]);
        Entry& e = w.perks[i];
        e.canHave = t.u(("m_" + n + "_CanHave").c_str());
        e.onWeapon = t.b(("m_PerkUpgrade_" + n + "_IsOnWeapon").c_str());
        if (i == kSilencer) continue;  // (no m_Silencer_NameFake)

        // rabbids::FakeName (0x1005A630)
        const reflx::View fake = values.structField("m_" + n + "_NameFake");
        e.fake.isActivate = Tuning(fake, "rabbids::FakeName").b("m_IsActivate");
        e.fake.originalName = fake.stringField("m_Original_Name").value_or("");
        e.fake.withPerkName = fake.stringField("m_WithPerk_Name").value_or("");
        e.fake.bonusPerkName = fake.stringField("m_BonusPerk_Name").value_or("");
    }

    return w;
}

bool WeaponPerkForUpdagrade::counts(u32 perk) const {
    // 0x10054CB0
    if (perk == 7) {
        if (forceUpgrade) return true;
        for (u32 i = kFirePower; i <= kPrecision; i++)
            if (perks[i].canHave == 0 || !perks[i].onWeapon) return false;
        return perks[kScope].canHave != 0 && perks[kSilencer].canHave != 0;
    }

    if (perk > kSilencer) return false;

    // The jump table's cases: 0 and 1 end without the perk; 2 falls into 3 and 3 into 4
    for (u32 p = perk; p <= kSilencer; p++) {
        const Entry& e = perks[p];
        if (p >= kScope) return e.canHave != 0 || forceUpgrade;
        if (e.canHave != 0) return e.onWeapon || forceUpgrade;
        if (p <= kFiringSpeed) return false;
    }

    return false;
}

}  // namespace Rabbids
