#include "Rabbids/Flow/Universe.h"

#include <cmath>

#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/UserInterface/Menus/debug_input.h"
#include "Rabbids/UserInterface/Menus/debug_text.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Missions/MissionManager.h"

// Universe (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Universe.cpp                   (no class of its own)
//   basic_global.cpp               (no class of its own)
//   key_by_mission.cpp             (no class of its own)
//   flow_log.cpp                   (no class of its own)

namespace Rabbids {

namespace {
Universe* g_universe = nullptr;  // DAT_10379E8C
}

Universe::Universe(const reflx::View& values) {
    // 0x1018F370
    g_universe = this;
    loading_ = std::make_unique<LoadingManager>(values.structField("m_LoadingManager"));  // +0x58, 0x101B1C70
    saves_ = std::make_unique<SaveManager>(values.element("m_SaveManager", 0));          // +0xA4, 0x101B9030
    loadingCine_ = values.keyField("m_LoadingCine").value_or(0);
    introCine_ = values.keyField("m_IntroCine").value_or(0);
    minimumSavingDisplayDuration_ = values.f32Field("m_MinimumSavingDisplayDuration").value_or(0.0f);
    m_ControlTweaks_DeadZonesPercentage = values.f32Field("m_ControlTweaks_DeadZonesPercentage").value_or(0.0f);
    cheats_ = CheatModes::make(values);  // +0x1068..+0x108C
    mapLauncher_ = Gear::debugFeature(Gear::DebugFeature::Launcher);  // +0x113A

    // m_missionList (+0x3C..+0x44): the launcher's rows, a {m_wogKey, m_wogName} each
    for (size_t i = 0, n = values.arraySize("m_missionList"); i < n; ++i) {
        const reflx::View entry = values.element("m_missionList", i);
        mapLauncherList_.push_back(
            {entry.keyField("m_wogKey").value_or(0), entry.stringField("m_wogName").value_or("")});
    }

    // +0x1139 (0x1018F507): bootEnvironment::Interface vt+0x18 == 2; on PC the territory is -1 (read
    // as 1), so japanVersion_ stays false, unless the exe's /Region:JP sets it to 2 (0x5FEA10 -> vt+0x14):
    // ZD_REGION=JP
    japanVersion_ = Gear::debugRegion() == 2;
    gameFlow_ = std::make_unique<GameFlow>();  // +0x10CC, 0x1019B040 (0x128 bytes)
}

Universe::~Universe() {
    if (g_universe == this) g_universe = nullptr;
}

Universe* Universe::instance() { return g_universe; }

void Universe::init() {
    // 0x1018F740
    saves_->init();      // 0x101BCE60
    gameFlow_->init();   // 0x101A0870
    // (DAT_1038D7B4 +0x60's +0x424 = 0, +0x41C = -1: [I] that manager isn't loaded here)
}

void Universe::update(f32 dt) {
    // (The developer menus' text of the last frame goes, their buttons of this one are read: before
    // BasicGlobal's update, which the object pass runs after the Universe's)
    DebugText::beginFrame();
    if (DebugText::available()) DebugInput::frame();

    // 0x1018F770
    gameFlow_->update(dt);  // 0x101A0D00
    loading_->update();     // 0x101B24C0
    saves_->update();       // 0x101C0280
}

void Universe::managerReset() {
    // 0x1018F7E0
    gameFlow_->directStartCheck();  // 0x1019CAC0
    f32 zone = std::fabs(m_ControlTweaks_DeadZonesPercentage);
    if (zone - 1e-07f < 0.0f) zone = 1e-07f;
    m_ControlTweaks_DeadZonesPercentage = zone;
    if (g_io_Interface) g_io_Interface->padDeadZoneSet(zone);  // vt+0x28
}

namespace {
BasicGlobal* g_basicGlobal = nullptr; // 0x1018DB00 / 0x1018DCF0
}

BasicGlobal::BasicGlobal(const reflx::View& values) : m_Fonts(values.keyField("m_Fonts").value_or(0)) {
    g_basicGlobal = this;
}

BasicGlobal::~BasicGlobal() {
    if (g_basicGlobal == this) g_basicGlobal = nullptr;
}

BasicGlobal* BasicGlobal::instance() { return g_basicGlobal; }

void BasicGlobal::update(f32 dt) {
    // 0x1018DE90
    menus_.update(dt);
}

void BasicGlobal::reset() {
    // 0x1018DF00 (also 0x1018DE10's attach): the referenced font object's
    // first visual supplies STR's material in a played session.
    if (!m_Fonts || !g_ai_EngineInterface || !g_AIFunctionTable) return;
    OBJ* fonts = g_ai_EngineInterface->levelObjectGet(m_Fonts);
    MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, 3, 0) : nullptr;
    if (MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr)
        g_AIFunctionTable->STR_MaterialSet(material);
}

i32 enumValue(const reflx::View& v, const char* name) { return v.structField(name).i32Field("m_value").value_or(0); }

KeyByMission::KeyByMission(const reflx::View& v) {
    for (size_t i = 0, n = v.arraySize("m_Keys"); i < n; i++) {
        const reflx::View e = v.element("m_Keys", i);
        Entry k;
        k.fromMission = enumValue(e, "m_FromMission");
        k.fromObjective = enumValue(e, "m_FromObjective");
        k.key = e.keyField("m_Key").value_or(0);
        keys.push_back(k);
    }
}

i32 KeyByMission::pick(bool activeOnly) const {
    // 0x101B1B70
    MissionManager* mm = MissionManager::instance();
    if (!mm) return -1;
    i32 picked = -1;
    for (size_t i = 0; i < keys.size(); i++) {
        const Entry& e = keys[i];
        bool ok = i == 0 && e.fromMission == 0;
        if (!ok) {
            s_mission* m = mm->mission(e.fromMission);  // 0x102E6B40
            if (m && (m->active || (!activeOnly && m->validated))) {
                if (e.fromObjective == 0) {
                    ok = true;
                } else {
                    const s_objective* o = m->objective(e.fromObjective);  // 0x102E6DC0
                    ok = o && (o->active || (!activeOnly && o->validated));
                }
            }
        }

        if (ok) picked = i32(i);
    }

    return picked;
}

u32 KeyByMission::key() const {
    // 0x101B1F40 (the null key DAT_1037B3B4)
    const i32 i = pick(false);
    if (i != -1) return keys[size_t(i)].key;
    return keys.empty() ? 0 : keys[0].key;
}

namespace {
std::vector<FlowEvent>& events() {
    static std::vector<FlowEvent> e;
    return e;
}
}  // namespace

void flowLogAdd(const FlowEvent& event) {
    // (bounded: a session whose tool never takes them)
    if (events().size() < 8192) events().push_back(event);
}

std::vector<FlowEvent> flowLogTake() {
    std::vector<FlowEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace Rabbids
