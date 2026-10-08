#include "rabbids/managers/drc_manager.h"

#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"

namespace rabbids {

DRCManager::DRCManager(const reflx::View& values) {
    // 0x102AFF70's m_AvailableApplications (rabbids::DRCManager::s_application, 0x102B0330:
    // m_Object +0, m_Type +8, m_Group +0xC). (m_useDRC +0x30 and m_fullDRC +0x34, 0 in the PC data,
    // m_DefaultCamera +0x38 and m_DRCTouch_ClickMaxDistance +0x50 aren't read: nothing here uses
    // them)
    const size_t n = values.arraySize("m_AvailableApplications");
    for (size_t i = 0; i < n; i++) {
        const reflx::View e = values.element("m_AvailableApplications", i);
        zd_Application a;
        a.object = e.keyField("m_Object").value_or(0);
        a.type = e.i32Field("m_Type").value_or(-1);
        a.group = e.i32Field("m_Group").value_or(0);
        applications_.push_back(a);
    }
}

DRCManager::~DRCManager() {
    if (AIManager* m = AIManager::instance(); m && m->drc() == this) m->drcSet(nullptr);
}

void DRCManager::zd_Init() {
    if (AIManager* m = AIManager::instance()) m->drcSet(this);
}

DRCManager* DRCManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->drc() : nullptr;
}

ai::Model* DRCManager::application(i32 type) const {
    // 0x102AAB80: the first entry of the type, its object's first AI instance (OBJ_MDFGet(object,
    // 0x45, 0), ai::EngineInterface vt+0x2C)
    for (const zd_Application& a : applications_) {
        if (a.type != type) continue;
        zd_OBJ* o = a.object ? g_ai_EngineInterface->zd_KitObjectGet(a.object) : nullptr;
        if (!o) return nullptr;
        zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);
        return m ? g_ai_EngineInterface->zd_ModelGet(m) : nullptr;
    }
    return nullptr;
}

void DRCManager::backpackUpdate() {
    // 0x102AE950: off; with the quest items' application (+0x284), on when it holds 532, 533 or 534
    // (0x10210BE0). [I] Not mirrored: no quest items' application, so it stays off
    hasBackpack_ = false;
}

}  // namespace rabbids
