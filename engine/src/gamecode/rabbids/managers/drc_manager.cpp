#include "rabbids/managers/drc_manager.h"

#include "rabbids/class_registration.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/drc/drc_application.h"
#include "rabbids/hud/hud.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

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

void DRCManager::zd_Reset() {
    // 0x102AFD30's mirrored part
    ready_ = false;
    hasBackpack_ = false;
    hasPrepperPad_ = false;
    current_ = -1;
    for (zd_Entry& e : entries_) {
        e.app = nullptr;
        e.present = false;
    }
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

DRCApplication* DRCManager::applicationAt(i32 type) const {
    // 0x102AABF0
    return 0 <= type && type < kTypes ? entries_[size_t(type)].app : nullptr;
}

APPQuestItems* DRCManager::questItems() const {
    // 0x102AAF70
    return dynamic_cast<APPQuestItems*>(entries_[kQuestItems].app);
}

void DRCManager::appsInit() {
    // 0x102AB360: the listed applications' manager (+0x94: the object's first AI instance that is a
    // DRC application, 0x102A9DB0)
    for (const zd_Application& a : applications_) {
        zd_OBJ* o = a.object ? g_ai_EngineInterface->zd_KitObjectGet(a.object) : nullptr;
        if (!o) continue;
        if (DRCApplication* app = instanceOf<DRCApplication>(o)) app->managerSet(this, app->type());
    }
    // The table, in the order of its fills (the campaign's first; 21, 22, 24, 25 and 32 are the
    // same fill written out)
    for (i32 t : {11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32}) entryFill(t);
    for (i32 t : {12, 7, 18, 20, 23}) entryFill(t);
    // (FIRe's dps_application_* elements, the game manager's +0x1083 = 1, +0x6E0's flags: [I] not
    // mirrored)
}

void DRCManager::entryFill(i32 type) {
    // 0x102AA660
    const zd_Application* listed = nullptr;
    for (const zd_Application& a : applications_)
        if (a.type == type) {
            listed = &a;
            break;
        }
    if (!listed || !listed->object) return;
    zd_OBJ* o = g_ai_EngineInterface->zd_KitObjectGet(listed->object);
    if (!o) return;  // [I] the DLL's handle test (+8 > 0, +4): not loaded
    zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);
    // [I] An instance that isn't a mirrored DRC application (the scanner's, the minimap's, …)
    // leaves the entry absent
    auto* app = m ? dynamic_cast<DRCApplication*>(g_ai_EngineInterface->zd_ModelGet(m)) : nullptr;
    if (!app) return;
    zd_Entry& e = entries_[size_t(type)];
    e.app = app;
    e.group = listed->group;
    if (e.group == 1) {
        switch (type) {
            case 0xC: e.groupIndex = 1; break;
            case 0x14: e.groupIndex = 2; break;
            case 0x15: e.groupIndex = 3; break;
            case 0x16: e.groupIndex = 4; break;
            case 0x17: e.groupIndex = 5; break;
            case 0x18: e.groupIndex = 6; break;
            case 0x19: e.groupIndex = 7; break;
            case 0x20: e.groupIndex = 8; break;
            default: break;
        }
    }
    e.present = true;
    e.type = listed->type;
    app->managerSet(this, listed->type);
}

void DRCManager::update(f32 dt) {
    // 0x102ACE00 (the game flags' bits 4 and 8 clear: [I] the campaign's)
    if (!readyTest()) return;  // (the versus modes' switch alone: [I] not mirrored)
    backpackUpdate();
    prepperPadUpdate();
    switchUpdate(dt);
}

bool DRCManager::readyTest() {
    // 0x102AB000
    if (ready_) return true;
    PlayerManager* pm = PlayerManager::instance();
    if (!pm || pm->playerCount() != 1) return false;
    player_ = pm->slot(0);
    if (!player_ || !player_->actor || !player_->actor->inventory()) return false;
    zd_Hud* hud = zd_GameHud();
    if (!hud || !hud->drcPart()) return false;
    controller_ = player_->controller;
    if (!controller_) return false;
    current_ = -1;
    asked_ = 12;
    hudDrc_ = hud->drcPart();
    ready_ = true;
    return true;
}

void DRCManager::backpackUpdate() {
    // 0x102AE950: off; with the quest items' application (+0x284), on when it holds 532, 533 or 534
    // (0x10210BE0)
    hasBackpack_ = false;
    if (const APPQuestItems* q = questItems()) hasBackpack_ = q->has(0x214) || q->has(0x215) || q->has(0x216);
}

void DRCManager::prepperPadUpdate() {
    // 0x102AE9B0
    hasPrepperPad_ = false;
    if (const APPQuestItems* q = questItems()) hasPrepperPad_ = q->has(0x208) || q->has(0x209);
}

void DRCManager::switchUpdate(f32 dt) {
    // 0x102AD010
    i32 next = -1;
    if (current_ == -1) {
        // The minimap on (+0x188's vt+0x70(1)): [I] it isn't mirrored, so its entry is absent
        if (DRCApplication* minimap = entries_[kMiniMap].app) minimap->activeSet(true);
        next = kMiniMap;
    }
    for (i32 i = 0; i < kTypes; i++) {
        zd_Entry& e = entries_[size_t(i)];
        if (e.present && i != current_ && e.app->on()) {
            e.app->activeSet(false);
            groupOneOff_ = e.group == 1;
        }
    }
    for (i32 i = 0; i < kTypes; i++) {
        zd_Entry& e = entries_[size_t(i)];
        if (e.present && i == current_ && !e.app->on()) {
            e.app->activeSet(true);
            next = i;
            // (Of group 1 with +0x6C0 clear: 0x102AC4F0, the player's behaviour 0x43: 4b)
        }
    }
    for (zd_Entry& e : entries_) {
        if (!e.present) continue;
        e.app->managerUpdate(dt);  // 0x101CF790
        e.app->zd_Update(dt);      // vt+0x1C
    }
    if (next != -1) current_ = next;  // (then 0x102AD320: 4b)
}

}  // namespace rabbids
