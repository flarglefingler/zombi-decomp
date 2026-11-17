// rabbids::GameManager's weapon handling: the categories the weapon types belong to, the handling
// level the game player's kills give in each, and the speed ratios of each level (Mng_Game.reflx's
// m_XP_* tables). docs/gameplay/firearms.md 7.1.
#include "Rabbids/Managers/GameManager.h"

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

void GameManager::weaponsRead(const reflx::View& values) {
    // 0x1028A1F0's: m_XP_WeaponsPerLevel (+0xFC, six curves), m_XP_WeaponsModifierPerLevel (+0x12C,
    // six rabbids::s_XP_WeaponProficiencyTweaksByLevel of 0x74 bytes: m_ProficiencyItems, then
    // m_ModifiersByLevel, five rabbids::s_XP_WeaponModifiers), m_XP_VersusWeaponLevel (+0x3E4)
    for (size_t c = 0; c < m_XP_WeaponsPerLevel.size(); c++)
        if (std::optional<u32> k = values.keyElement("m_XP_WeaponsPerLevel", c); k && *k)
            m_XP_WeaponsPerLevel[c] = curveGet(*k);
    for (size_t c = 0; c < m_XP_WeaponsModifierPerLevel.size(); c++) {
        const reflx::View e = values.element("m_XP_WeaponsModifierPerLevel", c);
        WeaponTweaks& w = m_XP_WeaponsModifierPerLevel[c];
        for (size_t i = 0, n = e.arraySize("m_ProficiencyItems"); i < n; i++)
            if (std::optional<u32> v = e.keyElement("m_ProficiencyItems", i)) w.proficiencyItems.push_back(i32(*v));
        for (size_t l = 0; l < w.modifiersByLevel.size(); l++) {
            Tuning t(e.element("m_ModifiersByLevel", l), "rabbids::s_XP_WeaponModifiers");
            WeaponModifiers& m = w.modifiersByLevel[l];
            m.reload = t.f("m_speedRatio_Reload");
            m.switchIn = t.f("m_speedRatio_Switch_In");
            m.switchOut = t.f("m_speedRatio_Switch_Out");
            m.aimIn = t.f("m_speedRatio_Aim_In");
            m.aimOut = t.f("m_speedRatio_Aim_Out");
        }
    }

    m_XP_VersusWeaponLevel = Tuning(values, kClassName).u("m_XP_VersusWeaponLevel");
}

i32 GameManager::weaponCategory(i32 weaponType) const {
    // 0x10059710
    for (size_t c = 0; c < m_XP_WeaponsModifierPerLevel.size(); c++) {
        const std::vector<i32>& items = m_XP_WeaponsModifierPerLevel[c].proficiencyItems;
        for (size_t i = items.size(); i-- > 0;)
            if (items[i] == weaponType) return i32(c);
    }

    return -1;
}

u32 GameManager::weaponLevel(u32 category, i32 xp) const {
    // 0x10289C40 (the game flags' bit 6, (+0x10CC)+0x84: the versus level; [I] taken as 0, T18)
    if (5 < category) return 0;
    const f32 x = f32(u32(xp)) + 0.5f;  // the kills as unsigned
    f32 f = g_AIFunctionTable->MTH_FloatCurve(m_XP_WeaponsPerLevel[category], x) + 0.5f;
    if (f < 0.0f) f = 0.0f;
    f = f32(i32(f));  // truncated
    const u32 level = 0.0f < f ? u32(f + 0.5f) : u32(i32(f - 0.5f));  // (the second only for 0: 0)

    return 4 < level ? 4 : level;
}

i32 GameManager::weaponMaxXp(u32 category) const {
    // 0x10289D20
    if (5 < category) return 0;
    const f32 f = f32(i32(g_AIFunctionTable->MTH_FloatCurveMaxXGet(m_XP_WeaponsPerLevel[category])));
    if (0.0f < f) return 0 < i32(f + 0.5f) ? i32(f + 0.5f) : 0;

    return 0 < i32(f - 0.5f) ? i32(f - 0.5f) : 0;
}

const WeaponModifiers* GameManager::weaponModifiers(u32 category, i32 level) const {
    // 0x10289D90: +0x13C + category × 0x74 + level × 0x14 (the DLL doesn't check the level; its
    // callers pass 0x10289C40's, 0..4)
    if (5 < category || level < 0 || 4 < level) return nullptr;
    return &m_XP_WeaponsModifierPerLevel[category].modifiersByLevel[size_t(level)];
}

}  // namespace Rabbids
