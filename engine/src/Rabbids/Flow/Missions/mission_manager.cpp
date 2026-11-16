#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Managers/achievement_manager.h"

#include <algorithm>
#include <cstdio>

#include "Gear/debug_switches.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/MissionRecap/mission_recap.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
MissionManager* g_instance = nullptr;  // DAT_1039602C

// The mission texts' file in the menus' text owner (0x102E6C80 / 0x102E6D20, and the voice lines of 0x102E60A0)
constexpr i32 kMissionTextFile = 2;

// The restore's special case (0x102E7600): the letters' mission, whose objectives only light their markers
constexpr i32 kLettersMission = 0x12;

void missionLog(i32 mission, i32 objective, i32 what) {
    FlowEvent e{FlowEvent::kMission, mission, objective, what};
    flowLogAdd(e);
}

// An objective's macro map sector (+0x24) but 20: the DRC manager's application 24 (0x102AABF0(0x18))
// told its objective's place (0x10215940)
void macroMapPlace(const s_objective& o, bool on) {
    if (o.macroMapSector == 20) return;
    DRCManager* drc = DRCManager::instance();
    if (APPMacroMap* map = drc ? drc->macroMap() : nullptr) map->objectivePlaceSet(o.macroMapSector, on);
}
}  // namespace

MissionManager::MissionManager(const reflx::View& values) {
    // 0x102E5970: the global; +0xAC = 1; then 0x102E7340 before the values are in (the loops over the
    // missions and the active list find none): the HUD's recap reset and the queues emptied
    g_instance = this;
    showMissions_ = true;
    recapReset();
    for (size_t i = 0, n = values.arraySize("m_missions"); i < n; i++)
        m_missions.emplace_back(values.element("m_missions", i));
    const reflx::View reminder = values.structField("m_ReminderDialogs");
    for (size_t i = 0, n = reminder.arraySize("m_Dialogs"); i < n; i++) {
        const reflx::View e = reminder.element("m_Dialogs", i);
        ReminderEntry r;
        r.mission = enumValue(e, "m_FromMission");
        r.objective = enumValue(e, "m_FromObjective");
        r.txdRank = e.structField("m_Dialog").i32Field("m_TxdRank").value_or(-1);
        reminders_.push_back(r);
    }

    for (size_t i = 0, n = values.arraySize("m_genericObjectives"); i < n; i++)
        m_genericObjectives.emplace_back(values.element("m_genericObjectives", i));
    m_displayTree = values.boolField("m_displayTree").value_or(false) ||
                    core::debugWordNamed(core::debugDisplayWords(), "missiontree");  // ZD_DEBUG_DISPLAYS
    missionActivationDuration_ = values.f32Field("m_missionActivationDisplayDuration").value_or(0.0f);
    missionValidationDuration_ = values.f32Field("m_missionValidationDisplayDuration").value_or(0.0f);
    missionDeactivationDuration_ = values.f32Field("m_missionDesactivationDisplayDuration").value_or(0.0f);
    objectiveActivationDuration_ = values.f32Field("m_objectiveActivationDisplayDuration").value_or(0.0f);
    objectiveValidationDuration_ = values.f32Field("m_objectiveValidationDisplayDuration").value_or(0.0f);
    objectiveDeactivationDuration_ = values.f32Field("m_objectiveDesactivationDisplayDuration").value_or(0.0f);
    nextObjectiveActivationDelay_ = values.f32Field("m_nextObjectiveActivationDelay").value_or(0.0f);
}

MissionManager::~MissionManager() {
    if (g_instance == this) g_instance = nullptr;
}

MissionManager* MissionManager::instance() { return g_instance; }

std::vector<MissionManager::SaveMission> MissionManager::saveCapture() const {
    // 0x102E7850: one record per mission and its objectives, by enum id.
    std::vector<SaveMission> out;
    out.reserve(m_missions.size());
    for (const s_mission& m : m_missions) {
        SaveMission r{m.enumID, m.active, m.validated, {}};
        for (const s_objective& o : m.objectives) r.objectives.push_back({o.enumID, o.active, o.validated});
        out.push_back(std::move(r));
    }

    return out;
}

void MissionManager::saveRestore(const std::vector<SaveMission>& saved) {
    // 0x101BE270 -> 0x102E7600: nothing for an empty record list (and nothing while a restore runs,
    // +0xC9; the capture's own guard, +0xC8, is never set around it here). The manager reset (0x102E7340),
    // then each saved mission found by its number: its flags, in the active list when active (0x102E6190);
    // each saved objective found in it by its number: its flags, then for mission 0x12 (the letters) its
    // marker on when active (0x102E7020), for any other the mission's activation again (0x102E5FC0) when
    // the mission and the objective are both active: the mission's banner queued and the objective
    // activated unless validated (its banner, its voice line, its marker). The save's capture is shut
    // meanwhile (0x102E7850 tests +0xC9), so an activation's capture (0x101BFC40) leaves the record alone.
    if (saved.empty() || restoring_) return;
    restoring_ = true;
    stateReset();

    for (const SaveMission& record : saved) {
        s_mission* m = mission(record.id);
        if (!m) continue;
        m->active = record.active;
        m->validated = record.validated;
        if (m->active) activeAdd(m);
        for (const SaveObjective& savedObjective : record.objectives) {
            s_objective* o = m->objective(savedObjective.id);
            if (!o) continue;
            o->active = savedObjective.active;
            o->validated = savedObjective.validated;
            if (m->enumID == kLettersMission) {
                if (o->active) markerApply(*o, true);
            } else if (m->active && o->active) {
                missionStart(*m, o->enumID);
            }
        }
    }

    genericObjectiveAdd();
    restoring_ = false;
}

void MissionManager::genericObjectiveAdd() {
    // 0x102E7600's end
    const Universe* u = Universe::instance();
    if (!u || !const_cast<Universe*>(u)->saves().hasLostItems()) return;  // 0x101BCE00
    s_mission* pick = nullptr;
    for (s_mission* m : active_)
        for (const s_objective& o : m->objectives)
            if ((o.validated || o.active) && o.type == 1 && (!pick || m->enumID != 0x12)) pick = m;
    if (!pick || pick->enumID == 0x12) {
        if (!active_.empty()) pick = active_.front();
    }

    if (!pick) return;

    // 0x102E68A0: the generic objectives' index of type 1
    const auto g = std::find_if(m_genericObjectives.begin(), m_genericObjectives.end(),
                                [](const s_objective& o) { return o.genericObjectiveType == 1; });
    if (g == m_genericObjectives.end()) return;
    s_objective o = *g;  // 0x102E5C70
    o.missionIndex = pick->index;                // +0x48 (+0x44 the mission)
    o.index = i32(pick->objectives.size());      // +0x4C
    pick->objectives.push_back(o);               // 0x102E9AB0
    pick->hasGenericObjective = true;            // +0x26
    objectiveStart(pick->objectives.back(), 0.0f);  // 0x102E60A0(0)
}

bool MissionManager::genericObjectiveDone(i32 type) {
    // 0x102E68E0
    sound(4);
    bool found = false;
    for (s_mission* m : active_) {
        bool again = false;
        for (s_objective& o : m->objectives) {
            if (o.genericObjectiveType != type) continue;
            if (!o.validated) {
                o.active = true;
                objectiveComplete(o);  // 0x102E83F0
                recapChanged();  // (+0xB4's +0x13C := 0x101)
            }

            if (type == 1) {
                m->hasGenericObjective = false;
                again = true;
            }

            found = true;
        }

        if (again)
            for (s_objective& o : m->objectives)
                if (o.active && !o.validated) objectiveStart(o, 0.0f);  // 0x102E60A0(0)
    }

    return found;
}

void MissionManager::recapReset(u8 hide) {
    if (Hud* hud = gameHud()) {
        hud->recapDisplay(0, 1);  // 0x1012ECC0
        hud->recapHideAll(hide);  // 0x1012F530
    }

    missionEntries_.clear();
    objectiveEntries_.clear();
}

void MissionManager::reset() {
    // 0x102E9B00
    bannerClock_ = 0;
    recapFlags_ = 0;
    showMissions_ = true;
    reminderDone_ = false;
    reminderFrames_ = 0;
    stateReset();
}

void MissionManager::stateReset() {
    // 0x102E7340
    genericObjectivesRemove();
    for (s_mission& m : m_missions) {
        m.active = m.validated = false;
        for (s_objective& o : m.objectives) {
            o.active = o.validated = false;
            markerApply(o, false);
            macroMapPlace(o, false);
        }
    }

    active_.clear();
    recapReset();
}

void MissionManager::init() {
    // 0x102E8A60
    for (size_t i = 0; i < m_missions.size(); i++) {
        s_mission& m = m_missions[i];
        m.index = i32(i);
        for (size_t k = 0; k < m.objectives.size(); k++) {
            m.objectives[k].index = i32(k);
            m.objectives[k].missionIndex = i32(i);
        }
    }

    recapReset();
    sounds_.init(object);                    // 0x10039B30 (+0xD0)
    soundList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10 (+0x114)

    // 0x102E8A60 ends with 0x101BE270: apply the saved mission state after WOR_Reinit's reset.
    if (Universe* u = Universe::instance()) u->saves().missionsRestore();
}

s_mission* MissionManager::mission(i32 enumID) {
    // 0x102E6B40
    for (s_mission& m : m_missions)
        if (m.enumID == enumID) return &m;
    return nullptr;
}

s_mission* MissionManager::missionAt(u32 index) {
    // 0x102E6B80
    return index < m_missions.size() ? &m_missions[index] : nullptr;
}

s_objective* MissionManager::genericObjective(i32 enumID) {
    // 0x102E6B00
    for (s_objective& o : m_genericObjectives)
        if (o.enumID == enumID) return &o;
    return nullptr;
}

s_mission* MissionManager::activeWithGenericObjective() {
    // 0x102E6C50
    for (s_mission* m : active_)
        if (m->hasGenericObjective) return m;
    return nullptr;
}

s_objective* MissionManager::objective(i32 missionID, i32 objectiveID) {
    // 0x102E6BB0
    s_mission* m = mission(missionID);
    return m ? m->objective(objectiveID) : nullptr;
}

void MissionManager::markerApply(const s_objective& o, bool apply) const {
    // The objective's +0x3C reference (the one its marker's start wrote, 0x101F01E0; else the data's
    // m_MiniMapObjective), its object's first AI modifier whose instance is a
    // rabbids::MiniMap_Objective (0x1001AFB0: OBJ_MDFGet 0x45 and the class registrator's test with
    // hash 0x299AA557), MDF_ControlApplySet on it. [I] The class test by the AI modifier's class name
    OBJ* obj = o.marker             ? g_AIFunctionTable->SCR_ObjRefResolve(o.marker)
               : o.miniMapObjective ? g_AIFunctionTable->OBJ_IsLoaded(o.miniMapObjective)
                                    : nullptr;

    if (!obj) return;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(obj, 0x45, i);
        if (!m) return;
        const char* name = g_ai_EngineInterface->modelClassNameGet(m);
        if (name && reflx::hashName(name) == 0x299AA557u) {
            g_AIFunctionTable->MDF_ControlApplySet(m, apply ? 1 : 0);
            return;
        }
    }
}

void MissionManager::sound(i32 item) {
    // 0x102E7310 (0x10039F00(list +0x114, item, the object, 0, 0, 0xFFFFFFFF, -1, -1, 0))
    sounds_.play(soundList_, item, object, 0, false, 0xFFFFFFFF, -1, -1, 0);
}

i32 MissionManager::itemCount(i32 type) const {
    // The DRC manager's application 12 (0x102AABF0(0xC): its slot of that type), the inventory's
    // (0x101F6E30). [I] Through DRCManager::application, the listed object of type 12
    const DRCManager* drc = DRCManager::instance();
    const auto* app = drc ? dynamic_cast<const AppInventory*>(drc->application(DRCManager::kInventory)) : nullptr;

    return app ? app->countOf(type) : 0;
}

bool MissionManager::bannerHeld() {
    // 0x102E6FF0: the DRC manager (AIManager +0x5C) and not 0x102AC010 (the game flags' bit 6 or the
    // backpack, DRC +0x6D9)
    const DRCManager* drc = DRCManager::instance();
    if (!drc) return false;
    const GameFlow* flow = GameFlow::instance();
    const bool multiplayer = flow && (flow->flags() & 0x40u);

    return !(multiplayer || drc->hasBackpack());
}

bool MissionManager::genericObjectivesRemove() {
    // 0x102E6810: the generic objectives (m_genericObjectiveType 1) out of the active missions
    bool removed = false;
    for (s_mission* m : active_) {
        const size_t before = m->objectives.size();
        m->objectives.erase(std::remove_if(m->objectives.begin(), m->objectives.end(),
                                           [](const s_objective& o) { return o.genericObjectiveType == 1; }),
                            m->objectives.end());
        removed = removed || m->objectives.size() != before;
    }

    return removed;
}

void MissionManager::activeAdd(s_mission* m) {
    // 0x102E6190: once
    if (std::find(active_.begin(), active_.end(), m) == active_.end()) active_.push_back(m);
}

void MissionManager::activeRemove(const s_mission* m) {
    const auto it = std::find(active_.begin(), active_.end(), m);
    if (it != active_.end()) active_.erase(it);
}

bool MissionManager::activate(i32 missionID, i32 objectiveID) {
    // 0x102E7070
    s_mission* m = mission(missionID);
    if (!m) return false;
    missionStart(*m, objectiveID);
    activeAdd(m);

    return true;
}

void MissionManager::missionStart(s_mission& m, i32 objectiveID) {
    // 0x102E5FC0
    if (m.validated) return;
    const bool was = m.active;
    m.active = true;
    m.validated = false;
    if (!was) missionLog(m.enumID, 0, 1);
    missionEntryAdd(1, m.index);
    if (s_objective* o = m.objective(objectiveID)) objectiveStart(*o, 0.0f);
    // (the AI director, DAT_10395FF4's 0x102E2950(5, the mission): [I] not mirrored)
}

void MissionManager::objectiveStart(s_objective& o, f32 delay) {
    // 0x102E60A0: unless validated (an active one is activated again, its banner too)
    if (o.validated) return;
    const bool was = o.active;
    o.active = true;
    o.validated = false;
    if (!was) missionLog(m_missions[size_t(o.missionIndex)].enumID, o.enumID, 1);
    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();
    entryAdd(1, 1, o.missionIndex, o.index, delay);

    // The Prepper's line for the objective (m_OasisRank_Voice, +0x1C, unless -1): entry `voice` of file 2
    // of the menus' text owner (the same file as the objectives' texts), sub-entry 0, priority 0
    // (0x10298830). The shipped PC file holds no entry at those ranks but one (M22), a line without a
    // voice, so nothing is heard (docs/gameplay/flow/dialogues.md 8)
    if (o.oasisRankVoice >= 0) {
        const PlayerManager* players = PlayerManager::instance();
        const u32 bank = players ? players->localizationMenuBank() : 0;
        OBJ* owner = bank ? g_ai_EngineInterface->objectGet(bank) : nullptr;

        if (DialogManager* dialogs = DialogManager::instance())
            dialogs->ownerPlay(owner, kMissionTextFile, false, o.oasisRankVoice, 0, 0);
    }

    markerApply(o, true);
    macroMapPlace(o, true);
}

MissionRecap* MissionManager::recapApplication() const {
    // 0x102AABF0(21) on the AI manager's DRC manager
    const DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<MissionRecap*>(drc->applicationAt(MissionRecap::kApplication)) : nullptr;
}

void MissionManager::recapChanged() {
    // +0xB4's +0x13C := 0x101 (the stored pointer is the DRC manager's application, always the same)
    if (player_)
        if (MissionRecap* recap = recapApplication()) recap->objectivesChanged();
}

void MissionManager::testPlayerTake() { player_ = true; }

bool MissionManager::validate(i32 missionID, i32 objectiveID) {
    // 0x102E71B0
    sound(4);
    s_mission* m = mission(missionID);
    if (!m) return false;
    s_objective* o = m->objective(objectiveID);
    if (!o || o->type != 0) return false;
    if (!o->validated) {
        if (o->enumID == i32(m->objectives.size())) completionMask(*m);
        o->active = o->validated = true;
        recapChanged();
        missionLog(m->enumID, o->enumID, 2);

        // Each active player (0x102DBCF0 over the four slots, PM+0x10C8 + 8 × i set) gets the
        // objective's m_ScoreReward ("Objective reward": 0x10024280, 0x102A8160)
        if (ScoreManager* score = ScoreManager::instance())
            for (i32 i = 0; i < 4; i++)
                if (const PlayerManager* pm = PlayerManager::instance(); pm && pm->player(u32(i)))
                    score->awardPoints(i, u32(o->scoreReward));
    }

    return true;
}

bool MissionManager::missionSilence(i32 missionID) {
    // 0x102E8650
    s_mission* m = mission(missionID);
    if (!m) return false;
    m->active = false;
    m->validated = true;
    for (s_objective& o : m->objectives) {
        o.active = false;
        o.validated = true;
        markerApply(o, false);
    }

    activeRemove(m);
    missionLog(m->enumID, 0, 3);
    return true;
}

bool MissionManager::objectiveSilence(i32 missionID, i32 objectiveID) {
    // 0x102E8740
    s_mission* m = mission(missionID);
    if (!m) return false;
    s_objective* o = m->objective(objectiveID);
    if (!o) return false;
    o->active = false;
    o->validated = true;
    markerApply(*o, false);
    missionLog(m->enumID, o->enumID, 3);
    if (m->validated) return true;
    bool all = true;
    for (const s_objective& k : m->objectives)
        if (!k.validated) {
            all = false;
            break;
        }
    m->active = !all;
    m->validated = all;
    if (all) {
        activeRemove(m);
        missionLog(m->enumID, 0, 3);
    }

    return true;
}

bool MissionManager::reset(i32 missionID) {
    // 0x102E7560
    s_mission* m = mission(missionID);
    if (!m || std::find(active_.begin(), active_.end(), m) == active_.end()) return false;

    // 0x102E74B0
    m->active = m->validated = false;
    for (s_objective& o : m->objectives) objectiveReset(o);
    activeRemove(m);
    missionLog(m->enumID, 0, 4);

    return true;
}

void MissionManager::objectiveReset(s_objective& o) {
    // 0x102E74F0
    o.active = o.validated = false;
    markerApply(o, false);
    macroMapPlace(o, false);
}

bool MissionManager::missionActive(i32 id) {
    const s_mission* m = mission(id);
    return m && m->active;
}

bool MissionManager::missionValidated(i32 id) {
    const s_mission* m = mission(id);
    return m && m->validated;
}

bool MissionManager::macroMapObjective(i32 level) const {
    // 0x102E6E20
    for (const s_mission* m : active_)
        for (const s_objective& o : m->objectives)
            if (o.active && o.macroMapSector == level && (m->enumID != 0x12 || o.type == 0)) return true;

    return false;
}

bool MissionManager::objectiveActive(i32 missionID, i32 objectiveID) {
    const s_objective* o = objective(missionID, objectiveID);
    return o && o->active;
}

bool MissionManager::objectiveValidated(i32 missionID, i32 objectiveID) {
    const s_objective* o = objective(missionID, objectiveID);
    return o && o->validated;
}

void MissionManager::completionMask(const s_mission& m) {
    // 0x102E7C00: the profile's progression mask of the difficulty (2 survival, SM+0xAFE; else 0
    // casual, SM+0xAFD, or 1) gets the mission's bit (its index); on a change the mask set, the
    // profile's change count (+0xEBC) up, [I] the UbiServices progress ("chicken" / "normal" /
    // "survival" and the count of bits) not sent; the completion percentage goes to 0x1019F8A0, empty
    Universe* u = Universe::instance();
    if (!u) return;
    SaveManager& sm = u->saves();
    const u32 mode = sm.survivorMode() ? 2u : (sm.casual() ? 0u : 1u);
    const u32 mask = sm.progressionMask(mode);
    const u32 now = mask | (1u << (u32(m.index) & 0x1F));

    if (now != mask) {
        sm.progressionMaskSet(mode, now);
        sm.changed();
    }
}

bool MissionManager::objectiveDone(const s_objective& o) const {
    // 0x102E8240: with player 0 (PM+0x10C4, +0x10C8): a plain objective when validated; an item
    // objective when the player's actor (+0x44) and the inventory holds its item (0x101F6E30)
    const PlayerManager* pm = PlayerManager::instance();
    Player* p = pm ? const_cast<PlayerManager*>(pm)->slot(0) : nullptr;
    if (!p) return false;
    if (o.type == 0) return o.validated;
    if (o.type == 1 && p->actor) return itemCount(o.itemType) != 0;

    return false;
}

void MissionManager::objectiveComplete(s_objective& o) {
    // 0x102E83F0
    if (!o.active) return;
    o.active = false;
    o.validated = true;
    missionLog(m_missions[size_t(o.missionIndex)].enumID, o.enumID, 5);

    // 0x102E83F0 compares the list indices (+0x48/+0x4C), not the enum IDs.
    if (AchievementManager* achievements = AchievementManager::instance()) {
        if (o.missionIndex == 5 && o.index == 6)
            achievements->award(8);
        else if (o.missionIndex == 7 && o.index == 6)
            achievements->award(9);
        else if (o.missionIndex == 13 && o.index == 1)
            achievements->award(10);
        else if (o.missionIndex == 15 && o.index == 1)
            achievements->award(11);
        else if (o.missionIndex == 17 && o.index == 1)
            achievements->award(12);
        else if (o.missionIndex == 19 && o.index == 1) {
            const Universe* universe = Universe::instance();
            const SaveManager* saves = universe ? &universe->saves() : nullptr;
            achievements->award(saves && saves->survivorMode() ? 19 : saves && saves->casual() ? 17 : 18);
        }
    }

    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();
    entryAdd(1, 0, o.missionIndex, o.index, 0.0f);
    recapChanged();
    markerApply(o, false);
    macroMapPlace(o, false);
}

void MissionManager::missionComplete(s_mission& m) {
    // 0x102E82C0
    m.active = false;
    m.validated = true;
    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();
    completionMask(m);
    missionEntryAdd(0, m.index);
    recapChanged();
    missionLog(m.enumID, 0, 2);
    // (the AI director, DAT_10395FF4: 0x102E2950(2, -1), (1, 1), (4, the mission), (5, ...), 0x102E14E0,
    // (5, ...): [I] not mirrored)
}

bool MissionManager::missionStep(s_mission& m) {
    // 0x102E80D0: each active objective that's done completed, and the one it names activated after
    // its delay (the manager's when < 0); in mission 18 every time, the letters (seven of item 0x218)
    // activate objective 9; then whether every objective is validated
    for (s_objective& o : m.objectives) {
        if (!o.active || !objectiveDone(o)) continue;
        objectiveComplete(o);
        if (o.nextObjectiveEnumID != 0)
            if (s_objective* next = m.objective(o.nextObjectiveEnumID))
                objectiveStart(*next,
                               o.nextActivationDelay < 0.0f ? nextObjectiveActivationDelay_ : o.nextActivationDelay);
        if (m.enumID == 0x12 && itemCount(0x218) == 7)
            if (s_objective* letters = m.objective(9))
                if (!letters->active && !letters->validated) objectiveStart(*letters, 0.0f);
    }

    for (const s_objective& o : m.objectives)
        if (!o.validated) return false;
    return true;
}

void MissionManager::update(f32 dt) {
    // 0x102E8B50
    const GameFlow* flow = GameFlow::instance();
    if (!flow) return;
    const u32 flags = flow->flags();
    if ((flags & 0x40u) || !(flags & 0x20u) || (flags & 0x18u)) return;
    if (!reminderDone_) {
        if (u32(flow->mode() - 1) < 2u) {
            // Fifteen frames in a row with no cinematic locking the players (0x10288DF0) or the
            // inputs (0x10288D60): the controls handed back, the reminder (0x102E72C0)
            const PlayerManager* pm = PlayerManager::instance();
            if (!pm || (!pm->cinematicLocksPlayers() && !pm->cinematicLocksInputs())) {
                if (++reminderFrames_ >= 15) {
                    reminderPlay();
                    reminderDone_ = true;
                }
            } else {
                reminderFrames_ = 0;
            }
        } else {
            reminderDone_ = true;
        }
    }

    // +0xB4 from the DRC manager's +0x2A0 (AIManager +0x5C), once it has one
    if (!player_ && recapApplication()) player_ = true;
    for (size_t i = 0; i < active_.size();) {
        s_mission* m = active_[i];
        if (!missionStep(*m)) {
            i++;
            continue;
        }

        active_.erase(active_.begin() + i32(i));
        missionComplete(*m);
        if (m->nextMissionEnumID != 0 && m->nextMissionObjectiveEnumID != 0)
            activate(m->nextMissionEnumID, m->nextMissionObjectiveEnumID);
    }

    if (m_displayTree) treeDisplay();  // +0x64 m_displayTree: the debug display 0x102E61F0(dt, 1)
    displayUpdate(dt);
}

i32 MissionManager::reminderPick(bool activeOnly) {
    // 0x102E55C0 (the manager's DAT_1039602C: this one)
    i32 picked = -1;
    for (size_t i = 0; i < reminders_.size(); i++) {
        const ReminderEntry& e = reminders_[i];
        if (i == 0 && e.mission == 0) {
            picked = 0;
            continue;
        }

        s_mission* m = mission(e.mission);
        if (!m) continue;
        if (!(m->active || (!activeOnly && m->validated))) continue;
        if (e.objective == 0) {
            picked = i32(i);
            continue;
        }

        const s_objective* o = m->objective(e.objective);
        if (o && (o->active || (!activeOnly && o->validated))) picked = i32(i);
    }

    return picked;
}

void MissionManager::reminderPlay() {
    // 0x102E72C0 ("mission reminder list")
    const i32 i = reminderPick(true);
    if (i == -1 || reminders_[size_t(i)].txdRank == -1) return;
    if (DialogManager* dm = DialogManager::instance())
        dm->ownerPlay(object, 0, false, reminders_[size_t(i)].txdRank, 0, 2);
}

}  // namespace rabbids
