#include "Rabbids/Flow/Universe.h"

#include <cmath>

#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Missions/MissionManager.h"

// The session's root objects of the gamecode (source; the classes are described in Universe.h). Universe makes the
// game flow, the loading manager and the save manager from the boot's AI_UniverseData and drives them each frame.
// BasicGlobal binds the global font and updates the developer menus. KeyByMission reads a table of level states by
// mission progression and picks the one that applies. The flow log is a bounded list of the flow's events that the
// tools take (the original has none).
// Was: Universe.cpp (no class of its own), basic_global.cpp (no class of its own), key_by_mission.cpp (no class of
// its own), flow_log.cpp (no class of its own).
// Specified in docs/gameplay/flow/campaign.md 1 and docs/gameplay/flow/streaming.md 2.

namespace Rabbids {

namespace {

// bootEnvironment::Interface vt+0x18's answer for the Japanese version (0x1018F507)
constexpr i32 kTerritoryJapan = 2;

// The smallest the pad's dead zone may be kept at (0x1018F7E0)
constexpr f32 kMinimumDeadZone = 1e-07f;

// The modifier type OBJ_MDFGet takes for an object's visual (the one VIS_MaterialGet then reads) [I]
constexpr i64 kModifierTypeVisual = 3;

// The flow log keeps this many events at most: a session whose tool never takes them must not grow without bound
constexpr size_t kMaximumFlowEvents = 8192;

Universe* g_universe = nullptr;  // DAT_10379E8C

}  // namespace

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
        const reflx::View missionEntry = values.element("m_missionList", i);
        mapLauncherList_.push_back(
            {missionEntry.keyField("m_wogKey").value_or(0), missionEntry.stringField("m_wogName").value_or("")});
    }

    // +0x1139 (0x1018F507): bootEnvironment::Interface vt+0x18 == 2; on PC the territory is -1 (read
    // as 1), so japanVersion_ stays false, unless the exe's /Region:JP sets it to 2 (0x5FEA10 -> 0x607F40 -> vt+0x14):
    // /Region:JP on the command line, or ZD_REGION=JP (Host/App/ExeOptions.h)
    japanVersion_ = g_bootEnvironment_Interface && g_bootEnvironment_Interface->territory() == kTerritoryJapan;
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
    f32 deadZone = std::fabs(m_ControlTweaks_DeadZonesPercentage);
    if (deadZone - kMinimumDeadZone < 0.0f) deadZone = kMinimumDeadZone;
    m_ControlTweaks_DeadZonesPercentage = deadZone;
    if (g_io_Interface) g_io_Interface->padDeadZoneSet(deadZone);  // vt+0x28
}

namespace {

BasicGlobal* g_basicGlobal = nullptr;  // 0x1018DB00 / 0x1018DCF0

}  // namespace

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
    MDF* visual = fonts ? g_AIFunctionTable->OBJ_MDFGet(fonts, kModifierTypeVisual, 0) : nullptr;
    if (MAT* material = visual ? g_AIFunctionTable->VIS_MaterialGet(visual) : nullptr)
        g_AIFunctionTable->STR_MaterialSet(material);
}

i32 enumValue(const reflx::View& values, const char* fieldName) {
    return values.structField(fieldName).i32Field("m_value").value_or(0);
}

KeyByMission::KeyByMission(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_Keys"); i < n; i++) {
        const reflx::View entryValues = values.element("m_Keys", i);
        Entry entry;
        entry.fromMission = enumValue(entryValues, "m_FromMission");
        entry.fromObjective = enumValue(entryValues, "m_FromObjective");
        entry.key = entryValues.keyField("m_Key").value_or(0);
        keys.push_back(entry);
    }
}

i32 KeyByMission::pick(bool activeOnly) const {
    // 0x101B1B70
    MissionManager* missionManager = MissionManager::instance();
    if (!missionManager) return -1;
    i32 picked = -1;
    for (size_t i = 0; i < keys.size(); i++) {
        const Entry& entry = keys[i];
        bool applies = i == 0 && entry.fromMission == 0;
        if (!applies) {
            s_mission* mission = missionManager->mission(entry.fromMission);  // 0x102E6B40
            if (mission && (mission->active || (!activeOnly && mission->validated))) {
                if (entry.fromObjective == 0) {
                    applies = true;
                } else {
                    const s_objective* objective = mission->objective(entry.fromObjective);  // 0x102E6DC0
                    applies = objective && (objective->active || (!activeOnly && objective->validated));
                }
            }
        }

        if (applies) picked = i32(i);
    }

    return picked;
}

u32 KeyByMission::key() const {
    // 0x101B1F40 (the null key DAT_1037B3B4)
    const i32 picked = pick(false);
    if (picked != -1) return keys[size_t(picked)].key;
    return keys.empty() ? 0 : keys[0].key;
}

namespace {

std::vector<FlowEvent>& events() {
    static std::vector<FlowEvent> log;
    return log;
}

}  // namespace

void flowLogAdd(const FlowEvent& event) {
    // (bounded: a session whose tool never takes them)
    if (events().size() < kMaximumFlowEvents) events().push_back(event);
}

std::vector<FlowEvent> flowLogTake() {
    std::vector<FlowEvent> taken = std::move(events());
    events().clear();
    return taken;
}

}  // namespace Rabbids
