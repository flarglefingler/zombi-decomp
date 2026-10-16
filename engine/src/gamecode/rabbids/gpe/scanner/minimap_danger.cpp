#include "rabbids/gpe/scanner/minimap_danger.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/projectiles/effect_zone.h"
#include "rabbids/tuning.h"
#include "rabbids/player/player_manager.h"
#include <algorithm>

namespace rabbids {
MiniMap_Danger::MiniMap_Danger(const reflx::View& v) {
    Tuning t(v, kClassName); // 0x101F0CA0
    radiusType_ = t.i("m_RadiusComputationType");
    radius_ = t.f("m_CircleRadius");
}
MiniMap_Danger::~MiniMap_Danger() {
    if (auto* pm = PlayerManager::instance()) pm->dangerRemove(object); // 0x101F0930
}
void MiniMap_Danger::applyOn(ai::Model* m) {
    auto* d = static_cast<MiniMap_Danger*>(m); // 0x101F09C0
    if (!d->retired_)
        if (auto* pm = PlayerManager::instance()) pm->dangerAdd(d->object, d);
}
void MiniMap_Danger::applyOff(ai::Model* m) {
    if (auto* pm = PlayerManager::instance()) pm->dangerRemove(m->object); // 0x101F0990
}
void PlayerManager::dangerAdd(zd_OBJ* object, MiniMap_Danger* danger) {
    // 0x101F09F0
    for (const auto& d : dangers_)
        if (g_AIFunctionTable->SCR_ObjRefResolve(d.object) == object) return;
    dangers_.push_back({g_AIFunctionTable->OBJ_ObjRefGet(object), danger});
}
void PlayerManager::dangerRemove(zd_OBJ* object) {
    // 0x101F0AD0: resolve both references (including an invalidated one during
    // destruction), erase the first match, preserving order.
    const auto* resolved = g_AIFunctionTable->SCR_ObjRefResolve(g_AIFunctionTable->OBJ_ObjRefGet(object));
    const auto it = std::find_if(dangers_.begin(), dangers_.end(), [resolved](const zd_Danger& d) {
        return g_AIFunctionTable->SCR_ObjRefResolve(d.object) == resolved;
    });
    if (it != dangers_.end()) dangers_.erase(it);
}
void MiniMap_Danger::zd_Reset() {
    flags_ = 3; retired_ = false; // 0x101F0C60
}
void MiniMap_Danger::zd_Start() {
    // 0x101F0BA0: attach the apply events, register, then compute a sphere's radius.
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOn, modifier, &applyOn);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    if (auto* pm = PlayerManager::instance()) pm->dangerAdd(object, this);
    if (radiusType_ == 0)
        if (auto* zone = g_AIFunctionTable->OBJ_MDFGet(object, 0x13, 0))
            if (g_AIFunctionTable->ZDE_TypeGet(zone) == 0)
                radius_ = g_AIFunctionTable->ZDE_SizeGet(zone);
}
bool MiniMap_Danger::explosionSet(zd_OBJ* object) {
    // 0x101F0ED0 -> 0x101626C0: an Effect_Zone's player damage curve (+0xE8).
    auto* effect = instanceOf<Effect_Zone>(object);
    auto* curve = effect ? effect->playerDamageCurve() : nullptr;
    if (!curve) return false;
    radiusType_ = 2;
    radius_ = g_AIFunctionTable->MTH_FloatCurveMaxXGet(curve);
    return true;
}
}
