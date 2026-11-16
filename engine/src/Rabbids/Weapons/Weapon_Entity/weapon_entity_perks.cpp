// rabbids::Weapon_Entity's perks (its m_MyWeaponPerk, rabbids::WeaponPerkForUpdagrade): the bits the
// workbench and the game player set (0x10054460, 0x100543C0) and the pass that turns them into the
// runtime values (0x10054F80). docs/gameplay/workbench.md 2.
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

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

}  // namespace rabbids
