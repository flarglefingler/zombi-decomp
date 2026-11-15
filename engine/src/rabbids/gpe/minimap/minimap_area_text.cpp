#include "rabbids/gpe/minimap/minimap_area_text.h"

#include "rabbids/class_registration.h"
#include "rabbids/drc/macro_map/app_macro_map.h"
#include "rabbids/gpe/scanner/scanner_pickable.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

// The hooks' and the methods' (0x101F1A40, 0x101F1A10)
void callbackApplyOn(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOff();
}

i32 methodApplyOn(ai::Model* m, const reflx::zd_MethodParams*) {
    callbackApplyOn(m);
    return 1;
}

i32 methodApplyOff(ai::Model* m, const reflx::zd_MethodParams*) {
    callbackApplyOff(m);
    return 1;
}

reflx::zd_Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &methodApplyOn},    // 0x101F1A40
    {"ApplyOff_CB", 0, 0, &methodApplyOff},  // 0x101F1A10
};

}  // namespace

MiniMap_AreaText::MiniMap_AreaText(const reflx::View& values) {
    // 0x101F1E60 with the reflected fields (0x101F1EA0)
    Tuning t(values, kClassName);
    macroMapLink_ = t.i("m_MacroMapLink");
    areaText_ = t.i("m_AreaText");
    textAlign_ = t.i("m_TextAlign");
    hubKey_ = t.key("m_CCTV_Hub");
    useSpecificFloor_ = t.b("m_Use_Specific_MiniMap_Floor");
    specificFloor_ = t.i("m_Specific_MiniMap_Floor_ID");
    visible_ = t.b("mb_Visible");
}

MiniMap_AreaText::~MiniMap_AreaText() {
    // 0x101F1A70
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextRemove(object);
}

void MiniMap_AreaText::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void MiniMap_AreaText::zd_Start() {
    // 0x101F1DF0
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextAdd(object, this);
}

void MiniMap_AreaText::applyOn() {
    // 0x101F1B20
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextAdd(object, this);
}

void MiniMap_AreaText::applyOff() {
    // 0x101F1AF0
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextRemove(object);
}

bool MiniMap_AreaText::shown() const {
    // 0x101F1B50
    if (visible_) return true;
    bool linkOpen = true;
    if (const DRCManager* drc = DRCManager::instance())
        if (const auto* map = dynamic_cast<const APPMacroMap*>(drc->applicationAt(DRCManager::kMacroMap)))
            linkOpen = macroMapLink_ < APPMacroMap::kLinks && map->linkOpen(macroMapLink_);
    bool hubAnalysed = true;
    if (hubKey_)
        if (zd_OBJ* o = g_ai_EngineInterface->zd_LevelObjectGet(hubKey_))
            if (const ScannerPickable* p = instanceOf<ScannerPickable>(o)) hubAnalysed = p->analysed();

    return linkOpen && hubAnalysed;
}

}  // namespace rabbids
