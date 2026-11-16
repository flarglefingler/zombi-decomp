#include "Rabbids/Gameplay/MiniMap/minimap_area_text.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

namespace {

// The hooks' and the methods' (0x101F1A40, 0x101F1A10)
void callbackApplyOn(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* t = dynamic_cast<MiniMap_AreaText*>(m)) t->applyOff();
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
    {"ApplyOn_CB", 0, 0, &methodApplyOn},    // 0x101F1A40
    {"ApplyOff_CB", 0, 0, &methodApplyOff},  // 0x101F1A10
};

}  // namespace

MiniMap_AreaText::MiniMap_AreaText(const reflx::View& values) {
    // 0x101F1E60 with the reflected fields (0x101F1EA0)
    Tuning t(values, kClassName);
    m_MacroMapLink = t.i("m_MacroMapLink");
    m_AreaText = t.i("m_AreaText");
    m_TextAlign = t.i("m_TextAlign");
    m_CCTV_Hub = t.key("m_CCTV_Hub");
    m_Use_Specific_MiniMap_Floor = t.b("m_Use_Specific_MiniMap_Floor");
    m_Specific_MiniMap_Floor_ID = t.i("m_Specific_MiniMap_Floor_ID");
    visible_ = t.b("mb_Visible");
}

MiniMap_AreaText::~MiniMap_AreaText() {
    // 0x101F1A70
    if (PlayerManager* pm = PlayerManager::instance()) pm->minimapAreaTextRemove(object);
}

void MiniMap_AreaText::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void MiniMap_AreaText::start() {
    // 0x101F1DF0
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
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
            linkOpen = m_MacroMapLink < APPMacroMap::kLinks && map->linkOpen(m_MacroMapLink);
    bool hubAnalysed = true;
    if (m_CCTV_Hub)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(m_CCTV_Hub))
            if (const ScannerPickable* p = instanceOf<ScannerPickable>(o)) hubAnalysed = p->analysed();

    return linkOpen && hubAnalysed;
}

}  // namespace rabbids
