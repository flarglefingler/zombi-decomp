// rabbids::BunnyActor's difficulty values: the numbers a zombie takes from the profile's Easy
// ("Chicken") or Survivor byte, or Normal when neither is set (docs/gameplay/zombies.md 2.4, 4.4).
// Each is one small function of the DLL that tests 0x101BD080 (Easy, SM+0xAFD) and, when it is clear,
// 0x101BD280 (Survivor, SM+0xAFE); Rabbids/Save/SaveManager/profile_difficulty.h has both readers.

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Save/SaveManager/profile_difficulty.h"

namespace rabbids {

f32 BunnyActor::healthCoefficient() const {
    // 0x100967E0
    if (profileEasy()) return m_Health_EasyCoef;          // +0xBE0
    if (profileSurvivor()) return m_Health_SurvivorCoef;  // +0xBF4
    return 1.0f;
}

f32 BunnyActor::punchDamage() const {
    // 0x10096730
    f32 coefficient = 1.0f;
    if (profileEasy())
        coefficient = m_DamageFirstAttack_Punch_EasyCoef;  // +0xBE4
    else if (profileSurvivor())
        coefficient = m_DamageFirstAttack_Punch_SurvivorCoef;  // +0xBF8

    return m_DamageFirstattack_Punch * coefficient;  // +0xBC8
}

MathCurve* BunnyActor::punchCurve() const {
    // 0x100B3160, at the engage decision's roll
    if (profileEasy()) return m_CurveToPunchFromPlayerHealth_Easy;  // +0xBD8
    if (profileSurvivor()) return m_CurveToPunchFromPlayerHealth_Survivor;  // +0xBEC
    return m_CurveToPunchFromPlayerHealth;  // +0xBD0
}

f32 BunnyActor::helmetMax() const {
    // 0x10260200
    if (profileEasy()) return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy;          // +0xBE8
    if (profileSurvivor()) return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor;  // +0xC00
    return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet;                                    // +0x4F0
}

}  // namespace rabbids
