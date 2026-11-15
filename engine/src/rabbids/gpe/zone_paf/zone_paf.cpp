#include "rabbids/gpe/zone_paf/zone_paf.h"

#include <cmath>

#include "rabbids/class_registration.h"
#include "rabbids/curves.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/paf.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {
i32 activateZone(ai::Model* model, const reflx::zd_MethodParams* params) {
    // 0x10184EB0 -> 0x10185190: raw SCR stock or ParamActivateZone.
    auto* zone = static_cast<GPE_ZonePaf*>(model);
    if (const auto stock = methodStock(params); !stock.empty())
        return zone->activate(stockWord(stock, 0) != 0, stockWord(stock, 4) != 0, stockFloat(stock, 20));
    const reflx::View* values = methodParams(params);
    if (!values) return 0;

    return zone->activate(values->boolField("m_On").value_or(false),
                          values->boolField("m_SetLifeTimeByTrigger").value_or(false),
                          values->f32Field("m_LifeTimeActif").value_or(0));
}

i32 zoneActive(ai::Model* model, const reflx::zd_MethodParams*) {
    // 0x10184EE0 -> 0x10185210: parameters are not read.
    return static_cast<GPE_ZonePaf*>(model)->active();
}

reflx::zd_Method methods[] = {{"Exec_ActivateZonePaf", 0, 0, activateZone},
                              {"Test_ZonePafIsActivate", 0, 0, zoneActive}};
}  // namespace

GPE_ZonePaf::GPE_ZonePaf(const reflx::View& values) {
    // 0x10184F10 / 0x101857A0: reflected defaults supply the damage and active lifetime.
    Tuning t(values, kClassName);
    active_ = t.b("m_IsActifAtStart");
    lifetime_ = t.f("m_ZonePaf_LifeTime");
    damageRadius_ = curveGet(t.key("m_Damage_Radius"));
    playerDamageRadius_ = curveGet(t.key("m_Damage_Radius_PCOnly"));
    damage_ = t.f("m_Constant_Damage");
    playerDamage_ = t.f("m_Constant_Damage_ifpc");
    frequency_ = t.f("m_CountPafBySeconde");
}

void GPE_ZonePaf::methodsRegister() { rabbids::methodsRegister(kClassName, methods); }

void GPE_ZonePaf::zd_Init() {
    // 0x101856A0: period falls back to one second for a nonpositive frequency.
    period_ = frequency_ > 0 ? 1.0f / frequency_ : 1.0f;
    elapsed_ = 0;
    zones_.clear();
    const auto& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, 0x13);
    for (i64 i = 0; i < count; ++i) zones_.push_back(ai.OBJ_MDFGet(object, 0x13, i));
}

bool GPE_ZonePaf::activate(bool on, bool setLifetime, f32 lifetime) {
    // 0x10185190: preserve target cooldowns when a script changes activation.
    active_ = on;
    if (setLifetime) lifetime_ = lifetime;
    elapsed_ = 0;

    return active_;
}

void GPE_ZonePaf::zd_Update(f32 dt) {
    // 0x10185090: overlap first, expire the active lifetime, then age/remove cooldowns.
    if (active_) {
        pafPass();
        if (lifetime_ >= 0 && elapsed_ >= lifetime_) active_ = false;
        elapsed_ += dt;
    }

    for (size_t i = 0; i < cooling_.size();) {
        cooling_[i].elapsed += dt;
        if (cooling_[i].elapsed < period_)
            ++i;
        else
            cooling_.erase(cooling_.begin() + i);
    }
}

void GPE_ZonePaf::pafPass() {
    // 0x10185220: at most twenty filtered sweep-and-prune overlaps per authored zone.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    for (zd_MDF* zone : zones_) {
        ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
        ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
        zd_OBJ* overlaps[20]{};
        const i64 count = ai.ZDE_OverlapSnPBvBvGetAllObj(zone, overlaps, 20);
        for (i64 i = 0; i < count; ++i) {
            zd_OBJ* target = overlaps[i];
            bool cooling = false;
            for (const Cooling& entry : cooling_)
                if (ai.SCR_ObjRefResolve(entry.object) == target) cooling = true;
            if (cooling) continue;

            const Puppet* puppet = instanceOf<Puppet>(target);  // 0x10140E70
            const bool player = puppet && puppet->entity() && puppet->entity()->type() == 0x15;
            const core::Vec3 origin = object->zd_PosGet(), position = target->zd_PosGet();
            const f32 dx = origin.x - position.x, dy = origin.y - position.y;
            const f32 distance = std::sqrt(dy * dy + dx * dx);  // horizontal, even for stacked floors
            zd_MTH_tt_Curve* curve = player ? playerDamageRadius_ : damageRadius_;
            f32 damage = player ? playerDamage_ : damage_;

            if (curve) {
                if (distance > ai.MTH_FloatCurveMaxXGet(curve)) continue;
                damage = ai.MTH_FloatCurve(curve, distance);
            }

            if (!(damage > 0)) continue;

            // The zone's banking is the PAF direction; no weapon, sender, impulse or hit part.
            zd_PafSend(ai.OBJ_MdfByRankGet(target, 0), 0x200, object->zd_BankingGet(), damage, 0, nullptr, origin, -1,
                       0, 0, zd_PafBodyPart{}, nullptr);
            cooling_.push_back({ai.OBJ_ObjRefGet(target), 0});
        }
    }
}

}  // namespace rabbids
