#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/APPMashing.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/TutorialManager.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"

// DRCManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   DRCManager.cpp                    (no class of its own)
//   DRCManager.cpp            (no class of its own)
//   DRCManager.cpp              (no class of its own)

namespace Rabbids {

bool DRCManager::Entry::on() const { return app ? app->on() : onState; }

void DRCManager::Entry::activeSet(bool on) {
    if (app)
        app->activeSet(on);  // vt+0x70
    else
        onState = on;
}

DRCManager::DRCManager(const reflx::View& values) {
    // 0x102AFF70's m_AvailableApplications (rabbids::DRCManager::s_application, 0x102B0330:
    // m_Object +0, m_Type +8, m_Group +0xC). (m_useDRC +0x30 and m_fullDRC +0x34, 0 in the PC data,
    // and m_DefaultCamera +0x38 aren't read: nothing here uses them.) m_DRCTouch_ClickMaxDistance
    // (+0x50): the touch's tap (0x1019A060)
    m_DRCTouch_ClickMaxDistance = values.f32Field("m_DRCTouch_ClickMaxDistance").value_or(0.0f);
    const size_t n = values.arraySize("m_AvailableApplications");
    for (size_t i = 0; i < n; i++) {
        const reflx::View e = values.element("m_AvailableApplications", i);
        AvailableApplication a;
        a.object = e.keyField("m_Object").value_or(0);
        a.type = e.i32Field("m_Type").value_or(-1);
        a.group = e.i32Field("m_Group").value_or(0);
        m_AvailableApplications.push_back(a);
    }
}

DRCManager::~DRCManager() {
    if (AIManager* m = AIManager::instance(); m && m->drc() == this) m->drcSet(nullptr);
}

void DRCManager::reset() {
    tutorials_ = {};  // +0x6C4..+0x6D4

    // 0x102AFD30's mirrored part
    sounds_.init(object);  // 0x10039B30 (its list +0x454 untracked, 0x10039B10)
    ready_ = false;
    hasBackpack_ = false;
    hasPrepperPad_ = false;
    current_ = -1;
    close_ = open_ = false;
    groupOneOff_ = false;
    travelAsked_ = quickViewAsked_ = false;  // (+0x6C1, +0x6C2: one word)
    jamMask_ = 0;  // (+0x670)
    zones_.fill(~0u);  // (+0x5C8..+0x5D8, +0x610: −1, the controller's zones not freed)

    // The carousel's (0x102AFD30)
    fadeOn_ = false;
    switchSkip_ = sliding_ = false;
    iconsSend_ = true;
    slideDone_ = false;
    fade_ = 0;
    swipe_ = 0;
    callShown_ = false;
    callAlpha_ = 1.0f;
    carouselFrame_ = -1;
    touchClose_ = touchOpen_ = swipeLeft_ = swipeRight_ = false;
    for (Entry& e : entries_) {
        e.app = nullptr;
        e.present = false;
    }
}

void DRCManager::init() {
    if (AIManager* m = AIManager::instance()) m->drcSet(this);
}

DRCManager* DRCManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->drc() : nullptr;
}

ai::Model* DRCManager::application(i32 type) const {
    // 0x102AAB80: the first entry of the type, its object's first AI instance (OBJ_MDFGet(object,
    // 0x45, 0), ai::EngineInterface vt+0x2C)
    for (const AvailableApplication& a : m_AvailableApplications) {
        if (a.type != type) continue;
        OBJ* o = a.object ? g_ai_EngineInterface->kitObjectGet(a.object) : nullptr;
        if (!o) return nullptr;
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);

        return m ? g_ai_EngineInterface->modelGet(m) : nullptr;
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

AppInventory* DRCManager::inventory() const { return dynamic_cast<AppInventory*>(entries_[kInventory].app); }

void DRCManager::appsInit() {
    // 0x102AB360: the listed applications' manager (+0x94: the object's first AI instance that is a
    // DRC application, 0x102A9DB0)
    for (const AvailableApplication& a : m_AvailableApplications) {
        OBJ* o = a.object ? g_ai_EngineInterface->kitObjectGet(a.object) : nullptr;
        if (!o) continue;
        if (DRCApplication* app = instanceOf<DRCApplication>(o)) app->managerSet(this, app->type());
    }

    // The table, in the order of its fills (the campaign's first; 21, 22, 24, 25 and 32 are the
    // same fill written out)
    for (i32 t : {11, 17, 16, 21, 22, 31, 26, 28, 29, 30, 10, 24, 25, 27, 19, 32}) entryFill(t);
    for (i32 t : {12, 7, 18, 20, 23}) entryFill(t);

    // The FIRe elements (vt+0x58 on their players). (The game manager's +0x1083 = 1 and +0x6E0's
    // flags: [I] not mirrored)
    struct Made {
        Element at;
        u32 player;
        const char* name;
    };

    static constexpr Made kMade[] = {
        {kAllItems, 2, "dps_application_backpack_all_items"},
        {kHack, 4, "dps_application_hack"},
        {kMinimap, 7, "dps_application_minimap"},
        {kBackpack, 2, "dps_application_backpack"},
        {kScanner, 4, "dps_application_scanner"},
        {kWeaponLevel, 2, "dps_application_weapon_level"},
        {kElQuestItems, 2, "dps_quest_items"},
        {kCctv, 1, "dps_cctv"},
        {kWorkbench, 1, "dps_workbench"},
        {kBackWorkbench, 1, "dps_back_workbench"},
        {kTags, 1, "dps_tags_application"},
        {kDigicode, 1, "dps_digicode"},
        {kMashing, 1, "dps_mashing_application"},
        {kElMacroMap, 2, "dps_macro_map"},
        {kMacroMapContent, 2, "dps_macro_map_content"},
        {kMcNotebook, 2, "dps_mc_notebook"},
        {kNotebookApp, 1, "dps_notebook_application"},
        {kCharacterId, 2, "dps_character_id"},
        {kTimeSurvived, 2, "dps_time_survived"},
        {kJam, 2, "dps_jam"},
    };
    for (const Made& m : kMade)
        elements_[m.at] = g_FIRe_FIRe_Interface ? g_FIRe_FIRe_Interface->movieElementCreate(m.player, m.name) : -1;
}

void DRCManager::applicationInputClear() { touchClose_ = close_ = open_ = swipeLeft_ = swipeRight_ = false; }

void DRCManager::callElementsShow(bool shown, bool includeBack) {
    if (auto* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementSetVisible(2, callEl_, shown);
        if (includeBack) fire->movieElementSetVisible(2, callBackEl_, shown);
    }
}

void DRCManager::elementsShow(const DRCApplication* app) {
    // 0x102AF880
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    auto show = [&](u32 player, Element e, bool on) { fire->movieElementSetVisible(player, elements_[e], on); };
    show(2, kHack, false);  // (the DLL's: +0x678 on player 2, whose element is player 4's)
    show(2, kBackpack, false);
    show(2, kAllItems, false);
    show(4, kScanner, false);
    show(2, kWeaponLevel, false);
    show(2, kElQuestItems, false);
    for (Element e : {kCctv, kWorkbench, kBackWorkbench, kTags, kDigicode, kMashing}) show(1, e, false);
    show(2, kElMacroMap, false);
    show(2, kMacroMapContent, false);
    show(1, kNotebookApp, false);
    show(2, kMcNotebook, false);
    show(2, kCharacterId, false);

    // The HUD's GamePad part's mission recap (+0x6DC's +0x18, dps_missionRecap), when it has one
    const HudElement* recap = hudDrc_ ? hudDrc_->element(4) : nullptr;
    if (recap) fire->movieElementSetVisible(2, recap->element(), false);

    // The table's entries are 0x1C apart from +0x54 (type 9's at +0x150); a null app matches none
    auto at = [&](i32 type) { return 0 <= type && type < kTypes ? entries_[size_t(type)].app : nullptr; };
    if (!app) return;
    if (app == at(kInventory)) {  // +0x1A4
        show(2, kBackpack, true);
        show(2, kAllItems, true);
    } else if (app == at(kMiniMap)) {  // +0x188: player 2's +0x674 and player 7's dps_application_minimap
        show(2, kAllItems, true);
        show(7, kMinimap, true);
    } else if (app == at(23)) {  // +0x2D8
        show(2, kWeaponLevel, true);
    } else if (app == at(21)) {  // +0x2A0: the mission recap, its GamePad part's element
        if (recap) fire->movieElementSetVisible(2, recap->element(), true);
    } else if (app == at(kAim)) {  // +0x24C
        show(7, kMinimap, false);
    } else if (app == at(9)) {  // +0x150
        show(2, kHack, true);
    } else if (app == at(kQuestItems)) {  // +0x284
        show(2, kElQuestItems, true);
    } else if (app == at(kMacroMap)) {  // +0x2F4
        show(2, kElMacroMap, true);
        show(2, kMacroMapContent, true);
    } else if (app == at(25)) {  // +0x310
        show(1, kNotebookApp, true);
    } else if (app == at(22)) {  // +0x2BC
        show(2, kCharacterId, true);
    }

    // Then by themselves: 17 (+0x230) the minimap's element hidden; 26 (+0x32C) the same and the
    // workbench's two shown; 27 (+0x348) the CCTV's and the back workbench's; 28 (+0x364) the tags';
    // 29 (+0x380) the digicode's and the back workbench's; the mashing's (30, +0x39C) its own; 32
    // (+0x3D4) the notebook application's
    if (app == at(17)) show(7, kMinimap, false);
    if (app == at(26)) {
        show(7, kMinimap, false);
        show(1, kWorkbench, true);
        show(1, kBackWorkbench, true);
    }

    if (app == at(27)) {
        show(7, kMinimap, false);
        show(1, kCctv, true);
        show(1, kBackWorkbench, true);
    }

    if (app == at(28)) {
        show(7, kMinimap, false);
        show(1, kTags, true);
    }

    if (app == at(29)) {
        show(7, kMinimap, false);
        show(1, kDigicode, true);
        show(1, kBackWorkbench, true);
    }

    if (app == at(kMashingApplication)) {
        show(7, kMinimap, false);
        show(1, kMashing, true);
    }

    if (app == at(32)) show(1, kNotebookApp, true);
}

void DRCManager::entryFill(i32 type) {
    // 0x102AA660
    const AvailableApplication* listed = nullptr;
    for (const AvailableApplication& a : m_AvailableApplications)
        if (a.type == type) {
            listed = &a;
            break;
        }
    if (!listed || !listed->object) return;
    Entry& e = entries_[size_t(type)];
    e.group = listed->group;

    if (e.group == 1) {
        switch (type) {
            case 0xC:
                e.groupIndex = 1;
                break;
            case 0x14:
                e.groupIndex = 2;
                break;
            case 0x15:
                e.groupIndex = 3;
                break;
            case 0x16:
                e.groupIndex = 4;
                break;
            case 0x17:
                e.groupIndex = 5;
                break;
            case 0x18:
                e.groupIndex = 6;
                break;
            case 0x19:
                e.groupIndex = 7;
                break;
            case 0x20:
                e.groupIndex = 8;
                break;
            default:
                break;
        }
    }

    e.present = true;
    e.type = listed->type;

    // Its AI instance (OBJ_MDFGet(object, 0x45, 0)). [I] One the world doesn't have, or that isn't a
    // mirrored DRC application (the sniper's, 10's, …), leaves no instance (Entry)
    OBJ* o = g_ai_EngineInterface->kitObjectGet(listed->object);
    MDF* m = o ? g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0) : nullptr;
    e.app = m ? dynamic_cast<DRCApplication*>(g_ai_EngineInterface->modelGet(m)) : nullptr;
    if (e.app) e.app->managerSet(this, listed->type);

    // A group-1 application's carousel icon (+0x0C) by its type: the inventory "1", 0x15 "3", 0x17
    // "4", the quest items (0x14) "9", the macro map (0x18) "6", 0x19 "7", 0x16 "8", 0x20 "10", any
    // other "2"
    if (e.group != 1) return;

    switch (e.type) {
        case 0xC:
            e.icon = "1";
            break;
        case 0x15:
            e.icon = "3";
            break;
        case 0x17:
            e.icon = "4";
            break;
        case 0x14:
            e.icon = "9";
            break;
        case 0x18:
            e.icon = "6";
            break;
        case 0x19:
            e.icon = "7";
            break;
        case 0x16:
            e.icon = "8";
            break;
        case 0x20:
            e.icon = "10";
            break;
        default:
            e.icon = "2";
            break;
    }
}

void DRCManager::managerUpdate(f32 dt) {
    // 0x102ACE00 (the game flags' bits 4 and 8 clear: [I] the campaign's)
    loot_trace::tick();
    if (loot_trace::on()) {
        // ZD_LOOT_TRACE: a line whenever the manager's loot-relevant state changes (the screen asked,
        // the inventory looting, its reference, its on flag)
        const AppInventory* inv = inventory();
        const u32 key = u32(current_ + 1) | u32(asked_ + 1) << 6 | (open_ ? 1u : 0u) << 12 | (close_ ? 1u : 0u) << 13 |
                        (inv && inv->looting() ? 1u : 0u) << 14 | (inv && inv->on() ? 1u : 0u) << 15 |
                        (inv && inv->lootRefSet() ? 1u : 0u) << 16;
        static u32 last = ~0u;

        if (key != last) {
            last = key;
            lootTrace("state change");
        }
    }

    events_ &= 0xFE3FFFFFu;
    if (readyTest()) {
        backpackUpdate();
        prepperPadUpdate();
        requests();
        callButtonsUpdate();  // 0x102AE350
        switchUpdate(dt);
        carouselUpdate();     // 0x102AD320
        jammingUpdate();      // 0x102AE7A0
        tutorialsUpdate();  // 0x102AE110
        tabInput();
    }

    // (else, in the versus modes, the switch alone: [I] not mirrored.) The events moved on: each
    // pair set during the frame seen the next (0x20 / 0x40 → 0x80 / 0x100, the inventory's 0x800 /
    // 0x1000 → 0x200 / 0x400, 0x2000 / 0x4000 → 0x8000 / 0x10000, 0x20000 / 0x40000 → 0x80000 /
    // 0x100000), the last frame's cleared
    for (u32 set : {0x20u, 0x800u, 0x2000u, 0x20000u}) {
        const u32 seen = set == 0x20u ? 0x80u : set == 0x800u ? 0x200u : set << 2;
        events_ &= ~(seen | (seen << 1));
        if (events_ & set) events_ = (events_ & ~set) | seen;
        if (events_ & (set << 1)) events_ = (events_ & ~(set << 1)) | (seen << 1);
    }
}

bool DRCManager::readyTest() {
    // 0x102AB000
    if (ready_) return true;
    PlayerManager* pm = PlayerManager::instance();
    if (!pm || pm->playerCount() != 1) return false;
    player_ = pm->slot(0);
    if (!player_ || !player_->actor || !player_->actor->inventory()) return false;
    Hud* hud = gameHud();
    if (!hud || !hud->drcPart()) return false;
    controller_ = player_->controller;
    if (!controller_) return false;

    // The touch zones, each made while it's none (0x10196AF0 on the controller)
    static constexpr f32 kRects[kZoneCount][4] = {
        {0.4f, 0.0f, 0.6f, 0.2f},        // +0x5C8
        {0.3f, 0.18f, 0.7f, 0.27f},      // +0x5CC
        {0.4f, 0.85f, 0.6f, 1.0f},       // +0x610
        {0.738f, 0.217f, 0.765f, 0.261f},  // +0x5D0
        {0.635f, 0.307f, 0.661f, 0.351f},  // +0x5D4
        {0.769f, 0.239f, 0.795f, 0.285f},  // +0x5D8
    };
    for (u32 z = 0; z < kZoneCount; z++)
        if (zones_[z] == ~0u) zones_[z] = controller_->zoneAdd(kRects[z][0], kRects[z][1], kRects[z][2], kRects[z][3]);

    // The call buttons', the carousel's and the fade's elements on FIRe's player 2 (vt+0x58), dps_call
    // shown (vt+0x74)
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        callEl_ = fire->movieElementCreate(2, "dps_call");
        fire->movieElementSetVisible(2, callEl_, true);
        callTxtEl_ = fire->movieElementCreate(2, "dps_call_txt");
        callBackEl_ = fire->movieElementCreate(2, "dps_call_back");
        callBackTxtEl_ = fire->movieElementCreate(2, "dps_call_back_txt");
        carouselEl_ = fire->movieElementCreate(2, "dps_carousel");
        fadeEl_ = fire->movieElementCreate(2, "dps_fade_screen");
    }

    current_ = -1;
    asked_ = 12;
    pm->mouseHeldSet(true);  // the keyboard input's +0x428 (DAT_1035C184, 0x100044E0(1))

    // Each GamePad tutorial's state (+0x6C4 + slot × 4): 0, or 6 when the tutorial manager's tutorial
    // 10 + slot can't be triggered again (0x102AAF90 gives the id, 0x102F1890 the answer)
    const TutorialManager* tutorials = TutorialManager::instance();
    for (size_t slot = 0; slot < tutorials_.size(); slot++)
        tutorials_[slot] = !tutorials || tutorials->canBeTriggered(10 + i32(slot)) ? 0 : 6;  // ([I] no manager: 0)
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

bool DRCManager::currentGroupOne() const {
    // 0x102ABD30 (−1 reads the table's entry −1, the manager's +0x40..+0x54: [I] taken as not)
    return 0 <= current_ && current_ < kTypes && entries_[size_t(current_)].group == 1;
}

bool DRCManager::inventoryShown() const {
    // 0x102ABDD0
    if (current_ == -1) return false;
    const AppInventory* inv = inventory();
    if (current_ == kInventory) return !(inv && inv->looting());
    if (entries_[size_t(current_)].group == 1) return true;
    if ((open_ || close_) && asked_ == kInventory) return !(inv && inv->looting());

    return (open_ || close_) && 0 <= asked_ && asked_ < kTypes && entries_[size_t(asked_)].group == 1;
}

void DRCManager::close(i32 type) {
    // 0x102AA5F0
    lootTrace(type == kInventory ? "close(inventory)" : "close(another application)");
    close_ = true;
    if (type == kInventory)
        if (AppInventory* inv = inventory(); inv && inv->looting()) inv->lootEnd();  // 0x101FA320(0)

    // The macro map travelling (its +0x8B4): the travel's close (0x102ACCF0)
    if (type == kMacroMap)
        if (const APPMacroMap* map = macroMap(); map && map->travel()) macroMapTravelClose();
    if (player_) player_->drcDisplaySet(false);
}

void DRCManager::lootOpen(AI_InteractiveObjectCallback* container) {
    // 0x102AC8C0
    if (!entries_[kInventory].present) {
        loot_trace::line("loot screen open request REFUSED: the inventory application isn't present");
        return;
    }

    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementSetVisible(2, elements_[kBackpack], true);
        fire->movieElementSetVisible(2, elements_[kAllItems], true);
    }

    if (AppInventory* inv = inventory()) inv->lootStart(container);  // (+0x1A4) 0x101FA320
    asked_ = kInventory;  // +0x650 (and +0x654: [I] its reader isn't traced)
    open_ = true;
    lootTrace("loot screen open request made");
}

void DRCManager::lootClose(AI_InteractiveObjectCallback* container, bool fromExit) {
    // 0x102ACC70
    lootTrace(fromExit    ? "loot close asked (the exit callback's use)"
              : container ? "loot close asked (with a container)"
                          : "loot close asked (no container)");
    close_ = true;
    if (!fromExit && container) container->closeByApp(player_);
}

void DRCManager::sniperOpen() {
    // 0x102AC480: entry 7's group at +0x120; the current entry's group at +0x5C + 0x1C*current.
    if (entries_[kSniper].group || current_ == -1 ||
        (0 <= current_ && current_ < kTypes && entries_[size_t(current_)].group))
        current_ = kSniper;
}

void DRCManager::mountedWeaponOpen() {
    // 0x102ACA60: already current means no second activation.
    constexpr i32 type = 19;
    if (current_ == type) return;
    Entry& entry = entries_[type];
    if (entry.group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = type;
    entry.activeSet(true);
}

void DRCManager::mountedWeaponClose() {
    // 0x102ACD70: the behaviour closes the application separately through the gun.
    if (current_ == 19) current_ = -1;
}

void DRCManager::tenOpen() {
    // 0x102AC5F0
    Entry& e = entries_[10];
    if (!e.present) return;
    if (e.group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = 10;
    e.activeSet(true);  // (+0x16C's vt+0x70(1), with an instance)
}

void DRCManager::applicationOpen(i32 type) {
    // 0x102AC4B0
    if (type < 0 || kTypes <= type) return;
    if (entries_[size_t(type)].group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = type;
}

void DRCManager::mashingOpen(i32 mode, OBJ* target) {
    // 0x102ACA00
    Entry& e = entries_[kMashingApplication];
    if (!e.present) return;
    if (auto* m = dynamic_cast<APPMashing*>(e.app)) m->setup(mode, 8, target);  // 0x102304C0
    if (e.group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kMashingApplication;
}

void DRCManager::mashingClose() {
    // 0x102ACD50
    if (entries_[kMashingApplication].present && current_ == kMashingApplication) current_ = -1;
}

void DRCManager::cctvOpen() {
    // 0x102AC640
    Entry& entry = entries_[kCctvApplication];
    if (!entry.present) return;
    applicationOpen(kCctvApplication);
    entry.activeSet(true);
}

void DRCManager::cctvClose() {
    // 0x102ACC30
    if (entries_[kCctvApplication].present && current_ == kCctvApplication) current_ = -1;
}

void DRCManager::workbenchOpen() {
    // 0x102ACB50
    Entry& e = entries_[kWorkbenchApplication];
    if (!e.present) return;  // +0x330
    if (e.group != 0 || current_ == -1 || entries_[size_t(current_)].group != 0) current_ = kWorkbenchApplication;
    if (auto* w = dynamic_cast<APPWorkbench*>(e.app)) w->questItemsSet(questItems());  // (+0xE8 = +0x284)
    e.activeSet(true);  // vt+0x70(1)
}

void DRCManager::workbenchClose() {
    // 0x102ACDE0
    if (entries_[kWorkbenchApplication].present && current_ == kWorkbenchApplication) current_ = -1;
}

void DRCManager::sniperClose() {
    // 0x102ACBB0: with the sniper's entry present (+0x11C), its application closed at once
    // (+0x118's vt+0xA0(0), 0x101D7EE0: the closing phase, 0x101D74B0, the scope's end and its
    // camera out of the game player's slot 1), then current 7 -> -1. So the minimap the next switch
    // turns on finds the slot without the scope's camera and keeps none to give back at its off
    Entry& e = entries_[kSniper];
    if (!e.present) return;
    if (e.app) e.app->closingStart(0.0f);  // (the DLL calls through +0x118 without a test)
    if (current_ == kSniper) current_ = -1;
}

bool DRCManager::appsUsable() const {
    // 0x102AA510
    if (!player_ || player_->drcLevel == 0) return false;
    PlayableActor* actor = player_->actor;
    if (!actor || actor->isRunning(0x46)) return false;
    if (const HumanPuppet* puppet = actor->puppet(); puppet && puppet->waterDepthOver(1.0f)) return false;

    return true;  // (the game manager's 0x10288D60: [I] true, docs/deviations.md T41)
}

bool DRCManager::pauseMayCome() const {
    // 0x102AA5C0 (unsigned compare, JA): with none current (-1) the word read is the manager's +0x40, the
    // application list's allocator slot in front of its data pointer (+0x44): the instance allocator 0x704520
    // zeroes the whole object, the constructor 0x102A9EB0 writes only +0x44, +0x48 and +0x4C of the list, and the
    // reflection loader (0xBB2570: data +4, count +8, capacity +0xC of the field) never touches its +0, so the
    // word is 0, below 2: no pause comes between applications (the minimap, group 2, is current in play)
    if (current_ < 0) return false;
    if (current_ >= kTypes) return true;  // (unreachable: the table has kTypes entries)

    return entries_[size_t(current_)].group >= 2 || current_ == 0x12 || current_ == 0x13;
}

bool DRCManager::groupOneMayOpen() const {
    // 0x102AA490
    if (currentGroupOne()) return true;
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!appsUsable() || !actor || !actor->canDo(0x43, false)) return false;
    if (!entries_[kInventory].present) return true;
    const AppInventory* inv = inventory();

    return !(inv && inv->naked());
}

void DRCManager::requests() {
    // 0x102AEA00
    if (g_AIFunctionTable->WOR_PauseIsActive(0, 0) != 0) {
        if (open_ || close_) lootTrace("requests held back: the world's pause is on");
        return;
    }

    const bool mayOpen = groupOneMayOpen();  // local_5

    // local_6: the current application of group 1 (the macro map not travelling, its +0x8B4)
    bool shown = current_ != -1 && entries_[size_t(current_)].group == 1;
    if (shown && current_ == kMacroMap) shown = macroMap() && !macroMap()->travel();
    const AppInventory* inv = inventory();
    const bool held = shown || (inv && inv->looting());
    if (!mayOpen && !held) {
        // (A four-byte write: the close set, the open and the carousel's two cleared)
        if (open_) lootTrace("open request DROPPED: the group-1 applications may not open and none is held");
        close_ = true;
        open_ = false;
    }

    if (open_) {
        lootTrace("open request taken");
        current_ = asked_;
        close_ = open_ = false;

        // The first GamePad tutorial (+0x6C4) on the TV (5) from the states 1 to 4: unless 5, 6, 0 or
        // the byte +0x6D8, which nothing sets (the reset and the mission recap's opening clear it)
        if (tutorials_[0] != 5 && tutorials_[0] != 6 && tutorials_[0] != 0) tutorials_[0] = 5;
    } else if (close_) {
        if (current_ != -1 && held) current_ = kMiniMap;
        close_ = open_ = false;
        elementsShow(applicationAt(current_));  // 0x102AF880
    }

    // (Neither: the swipe's switch +0x62C / +0x62D, the touch zones' pulls +0x628 / +0x629 and their
    // gestures' history: [I] not mirrored, docs/deviations.md T77)
    carouselInput();
}

void DRCManager::switchUpdate(f32 dt) {
    // 0x102AD010
    i32 next = -1;
    if (current_ == -1) {
        entries_[kMiniMap].activeSet(true);  // (+0x188's vt+0x70(1))
        next = kMiniMap;
    }

    // The inventory current (its entry's type not the macro map's, +0x1B8) and the travel asked (+0x6C1):
    // the macro map current, nothing else this frame
    if (current_ == kInventory && entries_[kInventory].type != kMacroMap && travelAsked_) {
        current_ = kMacroMap;
        return;
    }

    for (i32 i = 0; i < kTypes; i++) {
        Entry& e = entries_[size_t(i)];
        if (e.present && i != current_ && e.on()) {
            e.activeSet(false);
            groupOneOff_ = e.group == 1;
        }
    }

    for (i32 i = 0; i < kTypes; i++) {
        Entry& e = entries_[size_t(i)];
        if (e.present && i == current_ && !e.on()) {
            e.activeSet(true);
            next = i;
            if (e.group == 1 && !groupOneOff_) groupOneStart(i);
        }
    }

    for (i32 i = 0; i < kTypes; i++) {
        Entry& e = entries_[size_t(i)];
        if (!e.present) continue;
        if (!e.app) continue;  // ([I] an application not mirrored: the sniper's (7), 10's; T77)
        e.app->managerUpdate(dt);  // 0x101CF790
        e.app->update(dt);      // vt+0x1C
    }

    if (next != -1) {
        current_ = next;
        carouselUpdate();  // 0x102AD320
    }

    closeButtonInput();
}

void DRCManager::groupOneStart(i32 type) {
    // 0x102AC4F0
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor) return;
    const CAM_PlayableActorCamera* cam = player_->camera();  // (0x100DF330(4): the game player's camera)
    sounds_.playItem(9, false, cam ? cam->object : nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180

    // The macro map with the travel asked (+0x6C1): no behaviour (the manhole's interaction holds the
    // player)
    if (entries_[size_t(type)].type == kMacroMap && travelAsked_) return;
    if (actor->isRunning(0x43) && !backpack_.null()) {
        // The running behaviour's id (vt+0x20, no effect) and its restart (0x10105E30)
        if (BehaviourRecord* record = backpack_.record())
            if (auto* b = dynamic_cast<BehaviourBackpack*>(record->behaviour.get())) b->restart();
        return;
    }

    if (actor->canDo(0x43, true)) actor->startDirect(backpack_, behaviourBackpackMake());  // 0x102A9C40
}

void DRCManager::tabInput() {
    // 0x102AE1D0
    if (!hasBackpack_ || !player_ || !controller_) return;
    const PlayableActor* actor = player_->actor;
    const HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    if (!puppet || !puppet->onGround()) return;  // (vt+0xCC)
    if (player_->pad == -1) return;
    if (controller_->held(5)) return;  // the scope
    if (controller_->held(25) && controller_->changed(25)) open_ = true;
}

// rabbids::DRCManager's script methods and its GamePad tutorials' states (docs/gameplay/flow/
// tutorials.md 3).
void DRCManager::tutorialsUpdate() {
    // 0x102AE110
    const i32 currentType = current_ >= 0 && size_t(current_) < entries_.size() ? entries_[size_t(current_)].type : -1;
    for (size_t slot = 0; slot < tutorials_.size(); slot++) {
        i32& s = tutorials_[slot];
        switch (s) {
            case 2:
                if (currentType != kAim) s = 3;
                break;
            case 3:
                if (currentType == kAim) s = 2;
                break;
            case 4:
                s = 1;
                break;
            case 5:
                // 0x102AAF90: the slot's tutorial (10 + slot, enum 6E000E50), shown on the TV with no
                // time (−1)
                if (TutorialManager* t = TutorialManager::instance()) t->display(true, 10 + i32(slot), -1.0f);
                s = 6;

                break;
            default:
                break;
        }
    }
}

namespace {
i32 displayDrcTutorial(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_DisplayDRCTutorial (0x102A9E50 -> 0x102AA9C0) {m_Type +0, m_visible +4} (0x4671AA86): the
    // GamePad tutorial m_Type's state 2 (m_visible) or 5 (not: the update then shows its tutorial on the
    // TV); 1
    auto* m = dynamic_cast<DRCManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;
    const i32 type = v->i32Field("m_Type").value_or(0);

    // ([I] a type past the five slots: the DLL writes past the array; ignored)
    if (type >= 0 && type < 5) m->tutorialSet(type, v->boolField("m_visible").value_or(false));
    return 1;
}

i32 displayInteractMessageWithDrc(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_DisplayInteractMessageWithDRC (0x102A9E80 -> 0x102AAA30) {m_Type, m_visible}: m_Type 1 with
    // the game player (+0x5BC): the players list's menu bank (+0x1000) file 7, entry 1 shown or hidden
    // as the HUD's GamePad message (0x1012E9F0). [I] Not mirrored: every call of the data has m_Type 0,
    // which does nothing; 1
    auto* m = dynamic_cast<DRCManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_DisplayDRCTutorial", 0, 0, &displayDrcTutorial},
    {"Exec_DisplayInteractMessageWithDRC", 0, 0, &displayInteractMessageWithDrc},
};
}  // namespace

void DRCManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::DRCManager's touch buttons: the readiness's zones (0x102AB000) the applications' screens
// share, on PC the mouse's left button: the close button (the X at the screen's top right) that
// the switch reads for the group-1 applications (0x102AD010's end), and the buttons an application
// asks for (0x102ABEA0: the mashing's give-up). docs/gameplay/inventory.md 9.4, The close button.
bool DRCManager::buttonReleased(i32 group, i32 which) const {
    // 0x102ABEA0
    if (current_ < 0 || current_ >= kTypes || entries_[size_t(current_)].group != group) return false;
    if (!controller_ || !(controller_->touchFlags() & 0x20)) return false;
    const u32 zone = which == 1 ? zones_[kZoneButton1] : which == 2 ? zones_[kZoneButton2] : zones_[kZoneClose];

    return controller_->zoneReleased(zone) && controller_->zoneStartInside(zone);  // 0x101D3560, 0x10196CC0
}

void DRCManager::closeButtonInput() {
    // 0x102AD010's end
    if (!currentGroupOne() || !controller_) return;
    if (!(controller_->touchFlags() & 0x20)) return;  // (+0x620's +0x33A8)

    // The zone not free (+0x2A6), the inputs not locked (0x10288D60), released there (+0x2A3; as
    // 0x101D3560 reads them) and pressed there (0x10196CC0)
    if (!controller_->zoneReleased(zones_[kZoneClose])) return;
    if (!controller_->zoneStartInside(zones_[kZoneClose])) return;

    // The macro map current: nothing while its popup is shown or closed this frame (0x10214850,
    // 0x10217C20)
    APPMacroMap* map = macroMap();
    if (current_ == kMacroMap && map && (map->popupShown() || map->popupClosed())) return;
    const i32 type = entries_[size_t(current_)].type;
    close_ = true;  // +0x62A
    if (type == kMacroMap) {
        // Travelling: the travel's ask cleared, none current (when it's the macro map), its travel closed
        // (0x10215A40, +0x8B4, +0x8C4)
        if (map && map->travel()) {
            travelAsked_ = false;
            if (current_ == kMacroMap) current_ = -1;
            map->travelClose();
        }
    } else if (type == kInventory) {
        if (AppInventory* inv = inventory(); inv && inv->looting()) inv->lootEnd();  // 0x101FA320(0)
    }

    if (player_) player_->drcDisplaySet(false);  // 0x1019A8E0(0)
}

}  // namespace Rabbids
