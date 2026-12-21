#include "Rabbids/Flow/Loading/LoadingKinds.h"

#include <cmath>

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"

// LoadingKinds (source): the three objects of the data that start a load, each in its own part below.
// DynLoading streams a state in inside an area (a trigger zone asks the loading manager, keeping the worlds);
// SynchroLoading changes the area (an airlock door, the Palace lift: the game flow's level change);
// ShortcutLoading is a sewer manhole's interaction (unlock by mashing, then travel by the GamePad's map).
// Spec: docs/gameplay/flow/streaming.md, docs/gameplay/flow/macro_map.md 5.
// Was: dyn_loading.cpp, shortcut_loading.cpp, synchro_loading.cpp (each part keeps its comments, addresses and
// markers).

namespace Rabbids {

namespace {
// The load mode a streaming request carries (0x101B2310(state, 3, 1), DynLoading::load): the current worlds
// are kept while the state loads
constexpr i32 kLoadModeArea = 3;

// The tools' log (--flow) entries of a DynLoading (FlowEvent::kLoading): asked for (1) or dropped (0)
constexpr i32 kLogStateDropped = 0;
constexpr i32 kLogStateAsked = 1;

// ShortcutLoading: the generic action (saved with vt+0xFC) the use plays, by the manhole's lock (0x101B3570)
constexpr i32 kGenericActionUnlockedUse = 0x100002C;  // unlocked: the use opens the map to travel
constexpr i32 kGenericActionLockedUse = 0x1000029;    // locked: the use opens the mashing

// ShortcutLoading::use: the GamePad's mashing application's mode for a manhole (0x102ACA00(1, object))
constexpr i32 kMashingModeManhole = 1;

// ShortcutLoading::unlock: once the scanner's pickable is on the map, its minimap mark 0x13 (0x101DF010) and the
// state 5 the pickable is analysed with (0x101E0800(5, 1))
constexpr i32 kShortcutMinimapMark = 0x13;
constexpr i32 kPickableStateAnalysed = 5;

// ShortcutLoading::visualsUpdate: the object's MDF slot of the visuals (MDF_ControlRenderSet)
constexpr i32 kVisualMdfSlot = 3;

// SynchroLoading: the game flow's level change modes (0x101A0C00): 5 plays the ellipse cinematic, 6
// (m_NoEllipseCine) doesn't
constexpr i32 kLevelChangeModeEllipse = 5;
constexpr i32 kLevelChangeModeNoEllipse = 6;

// SynchroLoading: the trigger's second before the load, and the timer's value while it is not running
constexpr f32 kLoadDelaySeconds = 1.0f;
constexpr f32 kTimerStopped = -1.0f;

LoadingManager* loadingManager() {
    Universe* universe = Universe::instance();
    return universe ? &universe->loading() : nullptr;
}

// The universe's +0x74 / +0x81 test the update and Exec_Load share: a whole-session load wanted (the
// loading manager's wanted state to be loaded, with WOR_Reinit after its commit)
bool sessionLoadWanted(const LoadingManager& manager) {
    return manager.isWantedLoad(manager.wanted()) && manager.reinitAfter();
}

// The tools' log (--flow): asked for (kLogStateAsked) or dropped (kLogStateDropped)
void loadingLog(const DynLoading& dynLoading, i32 what, u32 state) {
    FlowEvent event{FlowEvent::kLoading, what, 0, i32(state)};
    event.object = dynLoading.object;
    flowLogAdd(event);
}
}  // namespace

DynLoading::DynLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")) {}

void DynLoading::init() { m_TriggerTest.bind(modifier); }

void DynLoading::update(f32) {
    // 0x101B13F0
    LoadingManager* manager = loadingManager();
    if (!manager || sessionLoadWanted(*manager)) return;

    // No state picked: the trigger firing picks one
    if (picked_ == 0) {
        if (CoopLink::guest()) {
            // Late arrivals can already be in the streamed room without having seen the trigger.
            const u32 state = m_TargetMapByMission.key();
            if (state && manager->isLoaded(state)) picked_ = state;
            return;
        }
        if (m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) load();
        return;
    }

    // A state picked: it stays while it loads (or, once loaded, while the manager wants a load);
    // otherwise it is dropped
    if (manager->isLoaded(picked_)) {
        if (!manager->isWantedLoad(manager->wanted())) return;
    } else if (manager->isWantedLoad(picked_)) {
        return;
    }

    if (m_TriggerTest.hasMethod()) m_TriggerTest.run();
    loadingLog(*this, kLogStateDropped, picked_);
    picked_ = 0;
}

void DynLoading::load() {
    // 0x101B12B0
    if (CoopLink::guest()) return;
    picked_ = m_TargetMapByMission.key();
    LoadingManager* manager = loadingManager();
    if (picked_ != 0) {
        loadingLog(*this, kLogStateAsked, picked_);

        // 0x101B2310(state, 3, 1) (0x101B24D0 before it, unread)
        if (manager) {
            if (CoopLink::host()) streamSend(object->saveKeyGet(), picked_);
            manager->request(picked_, kLoadModeArea, true);
        }
        return;
    }

    // None picked: the object switched off
    g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
}

bool DynLoading::loaded() const {
    const LoadingManager* manager = loadingManager();
    return picked_ != 0 && manager && manager->isLoaded(picked_);
}

bool DynLoading::loading() const {
    const LoadingManager* manager = loadingManager();
    return picked_ != 0 && manager && manager->isWantedLoad(picked_);
}

void DynLoading::execLoad() {
    // 0x101B11A0
    LoadingManager* manager = loadingManager();
    if (manager && !sessionLoadWanted(*manager) && picked_ == 0) load();
}

namespace {
i32 isLoaded(ai::Model* instance, const reflx::MethodParams*) {
    const auto* dynLoading = dynamic_cast<const DynLoading*>(instance);
    return dynLoading && dynLoading->loaded() ? 1 : 0;
}

i32 isLoading(ai::Model* instance, const reflx::MethodParams*) {
    const auto* dynLoading = dynamic_cast<const DynLoading*>(instance);
    return dynLoading && dynLoading->loading() ? 1 : 0;
}

i32 execLoadMethod(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* dynLoading = dynamic_cast<DynLoading*>(instance)) dynLoading->execLoad();
    return 1;
}

// The methods the scripts call: {name, hash (0: looked up by name), unused, function}
reflx::Method dynLoadingMethods[] = {
    {"Test_IsLoaded", 0, 0, &isLoaded},
    {"Test_IsLoading", 0, 0, &isLoading},
    {"Exec_Load", 0, 0, &execLoadMethod},
};
}  // namespace

void DynLoading::methodsRegister() { Rabbids::methodsRegister(kClassName, dynLoadingMethods); }

ShortcutLoading::ShortcutLoading(const reflx::View& values)
    : InteractiveCallback(values, kClassName), m_UnlockParams(values.structField("m_UnlockParams"), "m_Text"),
      m_NavigateParams(values.structField("m_NavigateParams"), "m_Text") {
    // 0x101B2FF0 and the fields 0x101B3F60 registers
    m_ShortcutId = enumValue(values, "m_ShortcutId");
    m_ClosedVisual = values.keyField("m_ClosedVisual").value_or(0);
    m_ActivatedVisual = values.keyField("m_ActivatedVisual").value_or(0);
}

void ShortcutLoading::reset() {
    // 0x101B3C50 (+0x98 0: a word nothing reads, T223)
    InteractiveCallback::reset();  // 0x1015E440
    enabledSet(true);              // +0xA1
    if (object) baseSet(object->posGet(), object->sightGet());  // +0x228, +0x21C (vt+0x18, vt+0x2C)
    unlocked_ = false;
    textSet(m_UnlockParams);  // 0x10098A10(+0x278)
}

void ShortcutLoading::init() {
    // 0x101B3BB0: with the game manager, its item of m_ShortcutId (by +4) discovered and it locked:
    // unlocked; its visuals
    if (const GameManager* gameManager = GameManager::instance(); gameManager && m_ShortcutId != 0) {
        for (const GameManager::ShortcutItem& item : gameManager->shortcuts()) {
            if (item.shortcutId == m_ShortcutId) {
                if (item.discovered && !unlocked_) unlock();  // 0x101B3AB0 (its visuals at its end)
                break;
            }
        }
    }

    visualsUpdate();  // 0x101B39E0
}

void ShortcutLoading::update(f32 dt) {
    // 0x101B3280
    callbackUpdate(dt);  // 0x1015D790
    if (object) baseSet(object->posGet(), object->sightGet());
}

void ShortcutLoading::startUse(Player* player) {
    // 0x101B3570
    savedActionSet(unlocked_ ? kGenericActionUnlockedUse : kGenericActionLockedUse);  // vt+0xFC
    InteractiveCallback::startUse(player);                                            // 0x1015E300
    OBJ* waypoint = reachWaypoint();                                                  // vt+0xD8
    if (!player || !waypoint || !reachTeleport() || !object) return;                  // (vt+0xDC)

    // The player's puppet's object's place (its actor +0x44, the puppet +0xBC's vt+0x94(0))
    const PlayableActor* actor = player->actor;
    const OBJ* body = actor && actor->puppet() ? actor->puppet()->object : nullptr;
    const Gear::Vec3 playerPos = body ? body->posGet() : Gear::Vec3{};
    const Gear::Vec3 waypointPos = waypoint->posGet();
    const Gear::Vec3 manholePos = object->posGet();
    const f32 distance = std::sqrt((waypointPos.y - manholePos.y) * (waypointPos.y - manholePos.y) +
                                   (waypointPos.x - manholePos.x) * (waypointPos.x - manholePos.x) +
                                   (waypointPos.z - manholePos.z) * (waypointPos.z - manholePos.z));

    // The direction from the player to the manhole, flat; the player on top of it: nothing placed
    Gear::Vec3 direction{manholePos.x - playerPos.x, manholePos.y - playerPos.y, 0.0f};
    if (!(1e-07f < std::fabs(direction.x)) && !(1e-07f < std::fabs(direction.y))) return;
    const f32 inverseLength = 1.0f / std::sqrt(direction.y * direction.y + direction.x * direction.x);
    direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * 0.0f};

    // The frame of that direction under the manhole's banking (vt+0x34, 0x102FF6F0), at its distance
    // back toward the player, set on the waypoint (vt+0x40)
    Gear::Vec3 rows[3];
    frameRows(direction, object->bankingGet(), rows);
    Gear::Mat4 frame;
    for (int row = 0; row < 3; row++) {
        frame.m[row * 4 + 0] = rows[row].x;
        frame.m[row * 4 + 1] = rows[row].y;
        frame.m[row * 4 + 2] = rows[row].z;
        frame.m[row * 4 + 3] = 0.0f;
    }

    frame.m[12] = manholePos.x - rows[1].x * distance;
    frame.m[13] = manholePos.y - rows[1].y * distance;
    frame.m[14] = manholePos.z - rows[1].z * distance;
    frame.m[15] = 1.0f;
    waypoint->matrixSetM44(&frame);
}

void ShortcutLoading::use(Player* player) {
    // 0x101B37D0
    InteractiveCallback::use(player);  // 0x1015E380 (its activation delegate: none)
    DRCManager* drc = DRCManager::instance();
    if (!drc) return;
    if (unlocked_) {
        drc->macroMapTravelOpen(object);  // 0x102AC9A0
    } else {
        drc->mashingOpen(kMashingModeManhole, object);  // 0x102ACA00(1, object)
    }
}

void ShortcutLoading::endUse(bool aborted) {
    // 0x101B3840: aborted, the macro map travelling: its travel closed, else the mashing's close
    if (aborted) {
        if (DRCManager* drc = DRCManager::instance()) {
            if (drc->macroMapTravelling()) {
                drc->macroMapTravelClose();  // 0x102ABE50, 0x102ACCF0
            } else {
                drc->mashingClose();  // 0x102ACD50
            }
        }
    }

    InteractiveCallback::endUse(aborted);  // 0x1015E3E0
}

void ShortcutLoading::unlock() {
    // 0x101B3AB0
    unlocked_ = true;
    textSet(m_NavigateParams);  // 0x10098A10(+0x28C)
    promptRefresh();            // 0x1015E020
    GameManager* gameManager = GameManager::instance();
    if (gameManager) gameManager->shortcutDiscover(m_ShortcutId);  // 0x101B38D0 on its +0x3E8
    if (ScannerPickable* pickable = object ? instanceOf<ScannerPickable>(object) : nullptr) {  // 0x1001B0F0
        if (!gameManager || gameManager->shortcutsTwoDiscovered()) {
            pickable->markAdd(kShortcutMinimapMark, nullptr, nullptr, 0, 0);  // 0x101DF010
            pickable->stateSet(kPickableStateAnalysed, true);                  // 0x101E0800(5, 1)
        }
    }

    visualsUpdate();
}

void ShortcutLoading::visualsUpdate() {
    // 0x101B39E0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto render = [&](u32 key, bool on) {
        OBJ* visualObject = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
        if (MDF* visual = visualObject ? ai.OBJ_MDFGet(visualObject, kVisualMdfSlot, 0) : nullptr)
            ai.MDF_ControlRenderSet(visual, on ? 1 : 0);
    };

    render(m_ActivatedVisual, unlocked_);
    render(m_ClosedVisual, !unlocked_);
}

namespace {
// The live SynchroLoadings (ours, co-op: a co-op new game's host loads the Nightmare's door's state at once, coop.md 12.34)
std::vector<SynchroLoading*>& synchroLoadings() {
    static std::vector<SynchroLoading*> instances;
    return instances;
}
}  // namespace

const std::vector<SynchroLoading*>& SynchroLoading::allInstances() { return synchroLoadings(); }

SynchroLoading::~SynchroLoading() { std::erase(synchroLoadings(), this); }

SynchroLoading::SynchroLoading(const reflx::View& values)
    : m_TriggerTest(values.structField("m_TriggerTest")), m_TargetMapId(enumValue(values, "m_TargetMapId")),
      m_TargetMapByMission(values.structField("m_TargetMapByMission")),
      m_NoEllipseCine(values.boolField("m_NoEllipseCine").value_or(false)) {
    synchroLoadings().push_back(this);
}

void SynchroLoading::reset() {
    // 0x101B48D0
    picked_ = 0;
    timer_ = kTimerStopped;
}

void SynchroLoading::init() {
    // 0x101B4780 (0x1019F8A0: nothing). [I] The trigger bound now (the original binds it as the
    // values load: ai::Trigger::bind)
    m_TriggerTest.bind(modifier);
}

void SynchroLoading::update(f32 dt) {
    // 0x101B47A0
    // The timer running: a second counted, then the load; the state picked dropped once the loading manager
    // neither wants nor has it
    if (kTimerStopped < timer_) {
        if (timer_ <= kLoadDelaySeconds) {
            timer_ = timer_ + dt;
            return;
        }

        if (picked_ == 0) {
            load();
            return;
        }

        Universe* universe = Universe::instance();
        const LoadingManager* manager = universe ? &universe->loading() : nullptr;
        if (manager && !manager->isWantedLoad(picked_) && !manager->isLoaded(picked_)) {  // 0x101B2500, 0x101B24D0
            picked_ = 0;
            g_AIFunctionTable->OBJ_ControlApplySet(object, 0);
        }

        return;
    }

    // Idle with no state picked: the trigger fired starts the timer and resets the missions' recap
    if (picked_ == 0 && m_TriggerTest.hasMethod() && m_TriggerTest.run() != 0) {
        timer_ = 0.0f;
        if (MissionManager* missions = MissionManager::instance()) missions->recapReset(0);  // 0x102E8FC0(0)
    }
}

void SynchroLoading::load() {
    // 0x101B46E0
    if (picked_ != 0) return;
    picked_ = m_TargetMapByMission.key();  // 0x101B1F40 (with the object's name, vt+0xC: the log's)
    if (picked_ == 0) {
        g_AIFunctionTable->OBJ_ControlApplySet(object, 0);  // none: the object switched off
        return;
    }

    Universe* universe = Universe::instance();
    if (!universe) return;
    if (!universe->gameFlow().lifeEnded()) universe->saves().snapshot();  // GF+0x14, 0x101C0020

    // (The mode stays an argument expression: as a named local it compiled to other instructions.)
    universe->gameFlow().levelChange(picked_, m_TargetMapId,
                                     m_NoEllipseCine ? kLevelChangeModeNoEllipse : kLevelChangeModeEllipse, true);
}

namespace {
// Exec_Load (0x101B4500 -> 0x101B46D0): the load (0x101B46E0); 1
i32 execLoad(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* synchroLoading = dynamic_cast<SynchroLoading*>(instance)) synchroLoading->load();
    return 1;
}

// The methods the scripts call: {name, hash (0: looked up by name), unused, function}
reflx::Method synchroLoadingMethods[] = {
    {"Exec_Load", 0, 0, &execLoad},
};
}  // namespace

void SynchroLoading::methodsRegister() { Rabbids::methodsRegister(kClassName, synchroLoadingMethods); }

}  // namespace Rabbids
