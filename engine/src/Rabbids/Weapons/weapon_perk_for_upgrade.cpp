// rabbids::WeaponPerkForUpdagrade, a weapon's m_MyWeaponPerk (0x1005A850). docs/gameplay/workbench.md 2.
#include "Rabbids/Weapons/weapon_perk_for_upgrade.h"

#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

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
