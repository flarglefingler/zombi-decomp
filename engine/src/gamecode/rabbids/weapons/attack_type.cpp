#include "rabbids/weapons/attack_type.h"

#include "rabbids/curves.h"
#include "rabbids/tuning.h"

namespace rabbids {

AttackType::AttackType(const reflx::View& values) {
    // 0x1004D5C0's fields (the perks' and the firing speed aren't read by what's mirrored)
    Tuning t(values, "rabbids::AttackType");
    shootAnimTimerBeforeSkip = t.f("m_ShootAnimTimer_BeforeSkip");
    reloadingDuration = t.f("m_Reloading_Duration");
    reloadingAnimationSpeed = t.f("m_Reloading_AnimationSpeed");
    chargingDuration = t.f("m_Charging_Duration");
    shootIsContinue = t.b("m_ShootIsContinue");
    damageCoefByDistance = curveGet(t.key("m_Damage_CoefByDistance"));
    damageNormal = t.f("m_Damage_Normal");
    damageNormalPerk = t.f("m_Damage_Normal_Perk");
    penetrationReduction = t.f("m_Damage_PenetrationPercentReductionAfterFirst");
    physicsImpulse = t.f("m_PhysicsImpulse");
}

}  // namespace rabbids
