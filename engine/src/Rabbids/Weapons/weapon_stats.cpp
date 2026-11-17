// A weapon's statistics' texts (Weapon_Entity's 0x10054750, 0x10054950, 0x10054E40, 0x10054630,
// 0x10054AC0, 0x10059530). docs/gameplay/inventory.md 9.4, The weapons' statistics;
// docs/gameplay/workbench.md 4.
#include "Rabbids/Weapons/weapon_stats.h"

#include <cstdio>

#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {

using P = WeaponPerkForUpdagrade;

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

}  // namespace Rabbids
