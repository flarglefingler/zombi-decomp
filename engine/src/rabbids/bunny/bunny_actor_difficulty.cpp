// rabbids::BunnyActor's difficulty values: the numbers a zombie takes from the profile's Easy
// ("Chicken") or Survivor byte, or Normal when neither is set (docs/gameplay/zombies.md 2.4, 4.4).
// Each is one small function of the DLL that tests 0x101BD080 (Easy, SM+0xAFD) and, when it is clear,
// 0x101BD280 (Survivor, SM+0xAFE); rabbids/flow/save_manager/profile_difficulty.h has both readers.

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/flow/save_manager/profile_difficulty.h"

namespace rabbids {

f32 BunnyActor::healthCoefficient() const {
    // 0x100967E0
    if (zd_ProfileEasy()) return healthEasyCoef_;          // +0xBE0
    if (zd_ProfileSurvivor()) return healthSurvivorCoef_;  // +0xBF4
    return 1.0f;
}

f32 BunnyActor::punchDamage() const {
    // 0x10096730
    f32 coefficient = 1.0f;
    if (zd_ProfileEasy())
        coefficient = punchEasyCoef_;  // +0xBE4
    else if (zd_ProfileSurvivor())
        coefficient = punchSurvivorCoef_;  // +0xBF8

    return punchDamage_ * coefficient;  // +0xBC8
}

zd_MTH_tt_Curve* BunnyActor::punchCurve() const {
    // 0x100B3160, at the engage decision's roll
    if (zd_ProfileEasy()) return punchCurveEasy_;  // +0xBD8
    if (zd_ProfileSurvivor()) return punchCurveSurvivor_;  // +0xBEC
    return punchCurve_;  // +0xBD0
}

f32 BunnyActor::helmetMax() const {
    // 0x10260200
    if (zd_ProfileEasy()) return helmetMaxEasy_;          // +0xBE8
    if (zd_ProfileSurvivor()) return helmetMaxSurvivor_;  // +0xC00
    return helmetMax_;                                    // +0x4F0
}

}  // namespace rabbids
