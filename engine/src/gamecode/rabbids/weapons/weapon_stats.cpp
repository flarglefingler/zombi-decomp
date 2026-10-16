// A weapon's statistics' texts (Weapon_Entity's 0x10054750, 0x10054950, 0x10054E40, 0x10054630).
// docs/gameplay/inventory.md 9.4, The weapons' statistics.
#include "rabbids/weapons/weapon_stats.h"

#include <cstdio>

#include "rabbids/tuning.h"

namespace rabbids {

namespace {

zd_WeaponStats::Perk perkRead(const reflx::View& perks, const char* name) {
    // m_<name>_CanHave, m_PerkUpgrade_<name>_IsOnWeapon, m_<name>_NameFake {m_IsActivate,
    // m_Original_Name, m_WithPerk_Name} (0x1005A850, rabbids::FakeName 0x1005A630)
    const std::string n(name);
    Tuning t(perks, "rabbids::WeaponPerkForUpdagrade");
    zd_WeaponStats::Perk p;
    p.canHave = t.u(("m_" + n + "_CanHave").c_str());
    p.onWeapon = t.b(("m_PerkUpgrade_" + n + "_IsOnWeapon").c_str());
    const reflx::View fake = perks.structField("m_" + n + "_NameFake");
    Tuning f(fake, "rabbids::FakeName");
    p.fake = f.b("m_IsActivate");
    p.original = fake.stringField("m_Original_Name").value_or("");
    p.withPerk = fake.stringField("m_WithPerk_Name").value_or("");
    return p;
}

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

}  // namespace

zd_WeaponStats zd_WeaponStats::read(const reflx::View& weapon) {
    zd_WeaponStats s;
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
    const reflx::View perks = weapon.structField("m_MyWeaponPerk");
    s.forceUpgrade = Tuning(perks, "rabbids::WeaponPerkForUpdagrade").b("m_DEBUG_ForceUpgrade");
    s.firePower = perkRead(perks, "FirePower");
    s.firingSpeed = perkRead(perks, "FiringSpeed");
    s.capacity = perkRead(perks, "ClipCapacity");
    s.precision = perkRead(perks, "Precision");
    return s;
}

std::string zd_WeaponStats::firePowerText() const {
    // 0x10054750: the fake name (+0x3E4: +0x3E8, the perk's +0x3EC); else the damage (the perk's
    // m_Damage_Normal_Perk), times the projectiles of a shot for the weapon types 0x10, 0xF and 2
    // (MULSS), truncated (FISTP with the control word's 0xC00) as "%u", kept in
    // m_FirePower_DisplayNameForWorkBench (+0x3D8)
    const bool on = firePower.on(forceUpgrade);
    if (firePower.fake) return on ? firePower.withPerk : firePower.original;
    f32 v = on ? damageNormalPerk : damageNormal;
    if (weaponType == 0x10 || weaponType == 0xF || weaponType == 2) v = f32(projectileCountByShot) * v;
    return printedU(u32(i64(v)));
}

std::string zd_WeaponStats::firingSpeedText() const {
    // 0x10054950: the fake name (+0x400: +0x404, the perk's +0x408); else, with the perk,
    // m_ShootAnimTimer_BeforeSkip_WithPerk (below 0, m_Firing_AnimationSpeed − 0.06), without
    // it the timer (below 0, m_Firing_AnimationSpeed), as "%.2f" (+0x3F4)
    const bool on = firingSpeed.on(forceUpgrade);
    if (firingSpeed.fake) return on ? firingSpeed.withPerk : firingSpeed.original;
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

std::string zd_WeaponStats::precisionText() const {
    // 0x10054E40: the fake name (+0x438: +0x43C, the perk's +0x440); else the move's and the idle's
    // opening angles summed (the perk's with it), as "%.2f" (+0x42C)
    const bool on = precision.on(forceUpgrade);
    if (precision.fake) return on ? precision.withPerk : precision.original;
    const f32 v = on ? openingAngleMovePerk + openingAngleIdlePerk : openingAngleMove + openingAngleIdle;  // (ADDSS)
    return printed("%.2f", double(v));
}

std::string zd_WeaponStats::capacityText() const {
    // 0x10054630: the fake name (+0x41C: +0x420, the perk's +0x424); else the clip's capacity (the
    // perk's m_Projectile_ClipCapacity_Perk) as "%u" (+0x410)
    const bool on = capacity.on(forceUpgrade);
    if (capacity.fake) return on ? capacity.withPerk : capacity.original;
    return printedU(on ? clipCapacityPerk : clipCapacity);
}

}  // namespace rabbids
