#include "Rabbids/Gameplay/MiniMap/minimap_danger.h"

#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/Tuning.h"

namespace rabbids {

namespace {

// The hooks' and the methods' (0x101F0900, 0x101F08D0: the instance from the AI modifier, its +0x1C)
void callbackApplyOn(ai::Model* m) {
    if (auto* d = dynamic_cast<MiniMap_Danger*>(m)) d->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* d = dynamic_cast<MiniMap_Danger*>(m)) d->applyOff();
}

i32 methodApplyOn(ai::Model* m, const reflx::MethodParams*) {
    callbackApplyOn(m);
    return 1;
}

i32 methodApplyOff(ai::Model* m, const reflx::MethodParams*) {
    callbackApplyOff(m);
    return 1;
}

reflx::Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &methodApplyOn},    // 0x101F0900
    {"ApplyOff_CB", 0, 0, &methodApplyOff},  // 0x101F08D0
};

}  // namespace

MiniMap_Danger::MiniMap_Danger(const reflx::View& values) {
    // 0x101F0C70 with the reflected fields (0x101F0CA0)
    Tuning t(values, kClassName);
    m_RadiusComputationType = t.i("m_RadiusComputationType");
    m_CircleRadius = t.f("m_CircleRadius");
}

MiniMap_Danger::~MiniMap_Danger() {
    // 0x101F0930
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerRemove(object);
}

void MiniMap_Danger::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void MiniMap_Danger::reset() {
    // 0x101F0C60
    iconState_ = 3;
    gone_ = false;
}

void MiniMap_Danger::start() {
    // 0x101F0BA0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerAdd(object, this);
    if (m_RadiusComputationType != 0) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* zone = ai.OBJ_MDFGet(object, 0x13, 0);
    if (zone && ai.ZDE_TypeGet(zone) == 0) m_CircleRadius = ai.ZDE_SizeGet(zone);
}

void MiniMap_Danger::applyOn() {
    // 0x101F09C0
    if (gone_) return;
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerAdd(object, this);
}

void MiniMap_Danger::applyOff() {
    // 0x101F0990
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapDangerRemove(object);
}

bool MiniMap_Danger::radiusFromCurve(MathCurve* curve) {
    // 0x101F0ED0
    if (!curve) return false;
    m_RadiusComputationType = 2;
    m_CircleRadius = g_AIFunctionTable->MTH_FloatCurveMaxXGet(curve);

    return true;
}

}  // namespace rabbids
