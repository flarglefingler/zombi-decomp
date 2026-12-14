// MissionManager (source): rabbids::MissionManager, the one object (Mng_Mission.obj in _kit_interne) that holds the
// missions and their objectives. This file has its construction from the reflected data, the finds and the tests the
// level scripts use, activate / validate / silence / reset, the update that chains an objective done to the next and a
// mission done to the next, the Prepper's reminder, the objectives' markers on the map, and the save's capture and
// restore. The recap banners and the debug tree are in Mission.cpp.
// Specified by docs/gameplay/flow/scripts.md 5 (the missions), docs/gameplay/flow/dialogues.md 8 (the objectives'
// voice lines) and docs/engine.md Direct starts (the tools' direct-start fixture).
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Managers/AIManager.h"

#include <algorithm>
#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/MissionRecap.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Coop/CoopLink.h"

namespace Rabbids {

namespace {
MissionManager* g_instance = nullptr;  // DAT_1039602C

// The mission texts' file in the menus' text owner (0x102E6C80 / 0x102E6D20, and the voice lines of 0x102E60A0)
constexpr i32 kMissionTextFile = 2;

// The manager's own sound kit (0x102E7310): the item played when an objective is validated (0x102E71B0, 0x102E68E0)
constexpr i32 kSoundValidation = 4;

// The flags that 0x102E7310 hands to the sound player (0x10039F00's `flags`): all bits. [I] The name is ours
constexpr i64 kSoundPlayFlags = 0xFFFFFFFF;

// The ids of the missions and objectives the code names (their m_enumID, the save's ids)

// The letters' mission (mission 18): its objectives only light their markers when a save is restored (0x102E7600),
// and its macro map objectives count only the plain ones (0x102E6E20)
constexpr i32 kLettersMission = 0x12;

// 0x102E80D0: the letters' objective, activated once the inventory holds all the letters
constexpr i32 kLettersObjective = 9;

// 0x102E80D0: the inventory's item type of one letter, and how many of them complete the set
constexpr i32 kLetterItemType = 0x218;
constexpr i32 kLetterCount = 7;

// An objective's m_type (+0x28)
constexpr i32 kPlainObjective = 0;  // validated by a script
constexpr i32 kItemObjective = 1;   // done when the inventory holds its item

// An objective's m_genericObjectiveType (+0x30): 1 is the dead survivor's bag (the lost mission items)
constexpr i32 kLostItemsGenericType = 1;

// An objective's m_MacroMapSector (+0x24) when it has none
constexpr i32 kNoMacroMapSector = 20;

// The `what` of missionLog: the FlowEvent::kMission codes
constexpr i32 kLogActivated = 1;
constexpr i32 kLogValidated = 2;
constexpr i32 kLogValidatedInSilence = 3;
constexpr i32 kLogReset = 4;
constexpr i32 kLogCompleted = 5;  // the update's: inactive, the validation's banner queued

// The objective number of missionLog / FlowEvent::kMission that stands for the mission itself ([I] the names of
// this block are ours)
constexpr i32 kWholeMission = 0;

// The recap banners' kinds and phases (DisplayEntry, 0x102E7A60)
constexpr i32 kKindObjective = 1;
constexpr i32 kPhaseValidated = 0;
constexpr i32 kPhaseActivated = 1;

// The four player slots whose players the validation rewards (0x102DBCF0)
constexpr i32 kPlayerSlots = 4;

// 0x102E7C00: the progression masks of the save, by difficulty (SaveManager::progressionMask's mode), and the mask
// of a mission's bit (its index, wrapped to 32 bits)
constexpr u32 kModeCasual = 0;
constexpr u32 kModeNormal = 1;
constexpr u32 kModeSurvival = 2;
constexpr u32 kMissionBitMask = 0x1F;

// 0x102E8B50: the Prepper's reminder plays in a continued game (GF+0xDC 1) or a rebirth (2), after this many frames in
// a row with no cinematic locking the players or the inputs; its dialogue's priority (DialogManager 0x10298830)
constexpr i32 kContinuedGameMode = 1;
constexpr u32 kContinuedGameModeCount = 2;  // the modes 1 and 2
constexpr u32 kReminderFrames = 15;
constexpr i32 kReminderPriority = 2;

// 0x102E83F0: the achievements (AchievementManager::award's index) of the objectives that complete one. The
// objectives are named by the list indices (+0x48 the mission's place in m_missions, +0x4C the objective's in its
// mission), not by the enum ids. [I] The names are ours: which achievement each index is, isn't traced.
constexpr u32 kAchievementMission5Objective6 = 8;
constexpr u32 kAchievementMission7Objective6 = 9;
constexpr u32 kAchievementMission13Objective1 = 10;
constexpr u32 kAchievementMission15Objective1 = 11;
constexpr u32 kAchievementMission17Objective1 = 12;

// Mission 19's objective 1 awards one of these by difficulty
constexpr u32 kAchievementMission19Casual = 17;
constexpr u32 kAchievementMission19Normal = 18;
constexpr u32 kAchievementMission19Survival = 19;

// 0x1001AFB0: the objective's marker is its object's first AI modifier (OBJ_MDFGet's type) whose class is
// rabbids::MiniMap_Objective (the class registrator's hash)
constexpr i32 kAiModifierType = 0x45;
constexpr u32 kMiniMapObjectiveClassHash = 0x299AA557u;

void missionLog(i32 mission, i32 objective, i32 what) {
    FlowEvent event{FlowEvent::kMission, mission, objective, what};
    flowLogAdd(event);
}

// An objective's macro map sector (+0x24) but 20: the DRC manager's application 24 (0x102AABF0(0x18))
// told its objective's place (0x10215940)
void macroMapPlace(const s_objective& objectiveData, bool on) {
    if (objectiveData.macroMapSector == kNoMacroMapSector) return;

    DRCManager* drcManager = DRCManager::instance();
    if (APPMacroMap* macroMap = drcManager ? drcManager->macroMap() : nullptr)
        macroMap->objectivePlaceSet(objectiveData.macroMapSector, on);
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

    const reflx::View reminderDialogs = values.structField("m_ReminderDialogs");
    for (size_t i = 0, n = reminderDialogs.arraySize("m_Dialogs"); i < n; i++) {
        const reflx::View dialogEntry = reminderDialogs.element("m_Dialogs", i);
        ReminderEntry reminder;
        reminder.mission = enumValue(dialogEntry, "m_FromMission");
        reminder.objective = enumValue(dialogEntry, "m_FromObjective");
        reminder.txdRank = dialogEntry.structField("m_Dialog").i32Field("m_TxdRank").value_or(-1);
        reminders_.push_back(reminder);
    }

    for (size_t i = 0, n = values.arraySize("m_genericObjectives"); i < n; i++)
        m_genericObjectives.emplace_back(values.element("m_genericObjectives", i));

    m_displayTree = values.boolField("m_displayTree").value_or(false) ||
                    Gear::debugWordNamed(Gear::debugDisplayWords(), "missiontree");  // ZD_DEBUG_DISPLAYS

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

// ---- The save's capture and restore ----

std::vector<MissionManager::SaveMission> MissionManager::saveCapture() const {
    // 0x102E7850: one record per mission and its objectives, by enum id.
    std::vector<SaveMission> captured;
    captured.reserve(m_missions.size());

    for (const s_mission& missionData : m_missions) {
        SaveMission record{missionData.enumID, missionData.active, missionData.validated, {}};
        for (const s_objective& objectiveData : missionData.objectives)
            record.objectives.push_back({objectiveData.enumID, objectiveData.active, objectiveData.validated});
        captured.push_back(std::move(record));
    }

    return captured;
}

void MissionManager::coopFollow(const std::vector<SaveMission>& host) {
    for (const SaveMission& hostMission : host) {
        s_mission* missionData = mission(hostMission.id);
        if (!missionData) continue;

        if (hostMission.active && !hostMission.validated && (!missionData->active || missionData->validated)) {
            missionData->validated = false;
            missionStart(*missionData, 0);
            activeAdd(missionData);
        }

        for (const SaveObjective& hostObjective : hostMission.objectives) {
            s_objective* objectiveData = missionData->objective(hostObjective.id);
            if (!objectiveData) continue;

            // validate() leaves both flags set until missionStep, which guests skip.
            // Finish the transition even if a local script already awarded validation.
            if (hostObjective.validated && (objectiveData->active || !objectiveData->validated)) {
                objectiveData->active = true;
                objectiveComplete(*objectiveData);
            } else if (hostObjective.active && !hostObjective.validated &&
                       (!objectiveData->active || objectiveData->validated)) {
                objectiveData->validated = false;
                objectiveStart(*objectiveData, 0.0f);
            } else if (!hostObjective.active && !hostObjective.validated &&
                       (objectiveData->active || objectiveData->validated)) {
                objectiveReset(*objectiveData);
                recapChanged();
            }
        }

        if (hostMission.validated && !missionData->validated) {
            activeRemove(missionData);
            missionComplete(*missionData);
        } else if (!hostMission.active && !hostMission.validated && (missionData->active || missionData->validated)) {
            missionData->active = missionData->validated = false;
            activeRemove(missionData);
            recapChanged();
        }
    }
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
        s_mission* missionData = mission(record.id);
        if (!missionData) continue;

        missionData->active = record.active;
        missionData->validated = record.validated;
        if (missionData->active) activeAdd(missionData);

        for (const SaveObjective& savedObjective : record.objectives) {
            s_objective* objectiveData = missionData->objective(savedObjective.id);
            if (!objectiveData) continue;

            objectiveData->active = savedObjective.active;
            objectiveData->validated = savedObjective.validated;

            if (missionData->enumID == kLettersMission) {
                if (objectiveData->active) markerApply(*objectiveData, true);
            } else if (missionData->active && objectiveData->active) {
                missionStart(*missionData, objectiveData->enumID);
            }
        }
    }

    genericObjectiveAdd();
    restoring_ = false;
}

void MissionManager::genericObjectiveAdd() {
    // 0x102E7600's end
    const Universe* universe = Universe::instance();
    if (!universe || !const_cast<Universe*>(universe)->saves().hasLostItems()) return;  // 0x101BCE00

    // The mission that gets the generic objective: the last active one that has an item objective active or
    // validated, but mission 0x12 only when it is the one found (else the first active mission)
    s_mission* pick = nullptr;
    for (s_mission* missionData : active_) {
        for (const s_objective& objectiveData : missionData->objectives) {
            if ((objectiveData.validated || objectiveData.active) && objectiveData.type == kItemObjective &&
                (!pick || missionData->enumID != kLettersMission))
                pick = missionData;
        }
    }

    if (!pick || pick->enumID == kLettersMission) {
        if (!active_.empty()) pick = active_.front();
    }

    if (!pick) return;

    // 0x102E68A0: the generic objectives' index of type 1
    const auto generic =
        std::find_if(m_genericObjectives.begin(), m_genericObjectives.end(), [](const s_objective& candidate) {
            return candidate.genericObjectiveType == kLostItemsGenericType;
        });
    if (generic == m_genericObjectives.end()) return;

    s_objective added = *generic;  // 0x102E5C70
    added.missionIndex = pick->index;             // +0x48 (+0x44 the mission)
    added.index = i32(pick->objectives.size());   // +0x4C
    pick->objectives.push_back(added);            // 0x102E9AB0
    pick->hasGenericObjective = true;             // +0x26
    objectiveStart(pick->objectives.back(), 0.0f);  // 0x102E60A0(0)
}

bool MissionManager::genericObjectiveDone(i32 type) {
    // 0x102E68E0
    sound(kSoundValidation);

    bool found = false;
    for (s_mission* missionData : active_) {
        bool startAgain = false;

        for (s_objective& objectiveData : missionData->objectives) {
            if (objectiveData.genericObjectiveType != type) continue;

            if (!objectiveData.validated) {
                objectiveData.active = true;
                objectiveComplete(objectiveData);  // 0x102E83F0
                recapChanged();  // (+0xB4's +0x13C := 0x101)
            }

            if (type == kLostItemsGenericType) {
                missionData->hasGenericObjective = false;
                startAgain = true;
            }

            found = true;
        }

        if (startAgain) {
            for (s_objective& objectiveData : missionData->objectives) {
                if (objectiveData.active && !objectiveData.validated)
                    objectiveStart(objectiveData, 0.0f);  // 0x102E60A0(0)
            }
        }
    }

    return found;
}

// ---- Reset and init ----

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

    for (s_mission& missionData : m_missions) {
        missionData.active = missionData.validated = false;

        for (s_objective& objectiveData : missionData.objectives) {
            objectiveData.active = objectiveData.validated = false;
            markerApply(objectiveData, false);
            macroMapPlace(objectiveData, false);
        }
    }

    active_.clear();
    recapReset();
}

void MissionManager::init() {
    // 0x102E8A60
    for (size_t i = 0; i < m_missions.size(); i++) {
        s_mission& missionData = m_missions[i];
        missionData.index = i32(i);

        for (size_t k = 0; k < missionData.objectives.size(); k++) {
            missionData.objectives[k].index = i32(k);
            missionData.objectives[k].missionIndex = i32(i);
        }
    }

    recapReset();
    sounds_.init(object);                      // 0x10039B30 (+0xD0)
    soundList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10 (+0x114)

    // 0x102E8A60 ends with 0x101BE270: apply the saved mission state after WOR_Reinit's reset.
    if (Universe* universe = Universe::instance()) universe->saves().missionsRestore();
}

// ---- The finds ----

s_mission* MissionManager::mission(i32 enumID) {
    // 0x102E6B40
    for (s_mission& missionData : m_missions)
        if (missionData.enumID == enumID) return &missionData;
    return nullptr;
}

s_mission* MissionManager::missionAt(u32 index) {
    // 0x102E6B80
    return index < m_missions.size() ? &m_missions[index] : nullptr;
}

s_objective* MissionManager::genericObjective(i32 enumID) {
    // 0x102E6B00
    for (s_objective& objectiveData : m_genericObjectives)
        if (objectiveData.enumID == enumID) return &objectiveData;
    return nullptr;
}

s_mission* MissionManager::activeWithGenericObjective() {
    // 0x102E6C50
    for (s_mission* missionData : active_)
        if (missionData->hasGenericObjective) return missionData;
    return nullptr;
}

s_objective* MissionManager::objective(i32 missionID, i32 objectiveID) {
    // 0x102E6BB0
    s_mission* missionData = mission(missionID);
    return missionData ? missionData->objective(objectiveID) : nullptr;
}

// ---- Helpers: the marker, the sound, the inventory, the banner hold ----

void MissionManager::markerApply(const s_objective& objectiveData, bool apply) const {
    // The objective's +0x3C reference (the one its marker's start wrote, 0x101F01E0; else the data's
    // m_MiniMapObjective), its object's first AI modifier whose instance is a
    // rabbids::MiniMap_Objective (0x1001AFB0: OBJ_MDFGet 0x45 and the class registrator's test with
    // hash 0x299AA557), MDF_ControlApplySet on it. [I] The class test by the AI modifier's class name
    OBJ* markerObject = nullptr;
    if (objectiveData.marker)
        markerObject = g_AIFunctionTable->SCR_ObjRefResolve(objectiveData.marker);
    else if (objectiveData.miniMapObjective)
        markerObject = g_AIFunctionTable->OBJ_IsLoaded(objectiveData.miniMapObjective);

    if (!markerObject) return;

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(markerObject, kAiModifierType, i);
        if (!modifier) return;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (className && reflx::hashName(className) == kMiniMapObjectiveClassHash) {
            g_AIFunctionTable->MDF_ControlApplySet(modifier, apply ? 1 : 0);
            return;
        }
    }
}

void MissionManager::sound(i32 item) {
    // 0x102E7310 (0x10039F00(list +0x114, item, the object, 0, 0, 0xFFFFFFFF, -1, -1, 0))
    sounds_.play(soundList_, item, object, 0, false, kSoundPlayFlags, -1, -1, 0);
}

i32 MissionManager::itemCount(i32 type) const {
    // The DRC manager's application 12 (0x102AABF0(0xC): its slot of that type), the inventory's
    // (0x101F6E30). [I] Through DRCManager::application, the listed object of type 12
    const DRCManager* drcManager = DRCManager::instance();
    const auto* inventory =
        drcManager ? dynamic_cast<const AppInventory*>(drcManager->application(DRCManager::kInventory)) : nullptr;

    return inventory ? inventory->countOf(type) : 0;
}

bool MissionManager::bannerHeld() {
    // 0x102E6FF0: the DRC manager (AIManager +0x5C) and not 0x102AC010 (the game flags' bit 6 or the
    // backpack, DRC +0x6D9)
    const DRCManager* drcManager = DRCManager::instance();
    if (!drcManager) return false;

    const GameFlow* flow = GameFlow::instance();
    const bool multiplayer = flow && (flow->flags() & GameFlow::kFlagMultiplayer);

    return !(multiplayer || drcManager->hasBackpack());
}

bool MissionManager::genericObjectivesRemove() {
    // 0x102E6810: the generic objectives (m_genericObjectiveType 1) out of the active missions
    bool removed = false;

    for (s_mission* missionData : active_) {
        const size_t before = missionData->objectives.size();
        missionData->objectives.erase(std::remove_if(missionData->objectives.begin(), missionData->objectives.end(),
                                                     [](const s_objective& candidate) {
                                                         return candidate.genericObjectiveType == kLostItemsGenericType;
                                                     }),
                                      missionData->objectives.end());
        removed = removed || missionData->objectives.size() != before;
    }

    return removed;
}

// ---- The active list ----

void MissionManager::activeAdd(s_mission* missionData) {
    // 0x102E6190: once
    if (std::find(active_.begin(), active_.end(), missionData) == active_.end()) active_.push_back(missionData);
}

void MissionManager::activeRemove(const s_mission* missionData) {
    const auto found = std::find(active_.begin(), active_.end(), missionData);
    if (found != active_.end()) active_.erase(found);
}

// ---- Activation ----

bool MissionManager::activate(i32 missionID, i32 objectiveID) {
    // 0x102E7070
    s_mission* missionData = mission(missionID);
    if (!missionData) return false;

    missionStart(*missionData, objectiveID);
    activeAdd(missionData);

    return true;
}

void MissionManager::missionStart(s_mission& missionData, i32 objectiveID) {
    // 0x102E5FC0
    if (missionData.validated) return;

    const bool wasActive = missionData.active;
    missionData.active = true;
    missionData.validated = false;

    if (!wasActive) missionLog(missionData.enumID, kWholeMission, kLogActivated);

    missionEntryAdd(kPhaseActivated, missionData.index);
    if (s_objective* objectiveData = missionData.objective(objectiveID)) objectiveStart(*objectiveData, 0.0f);
    // (the AI director, DAT_10395FF4's 0x102E2950(5, the mission): [I] not mirrored)
}

void MissionManager::objectiveStart(s_objective& objectiveData, f32 delay) {
    // 0x102E60A0: unless validated (an active one is activated again, its banner too)
    if (objectiveData.validated) return;

    const bool wasActive = objectiveData.active;
    objectiveData.active = true;
    objectiveData.validated = false;

    if (!wasActive)
        missionLog(m_missions[size_t(objectiveData.missionIndex)].enumID, objectiveData.enumID, kLogActivated);

    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();

    entryAdd(kKindObjective, kPhaseActivated, objectiveData.missionIndex, objectiveData.index, delay);

    // The Prepper's line for the objective (m_OasisRank_Voice, +0x1C, unless -1): entry `voice` of file 2
    // of the menus' text owner (the same file as the objectives' texts), sub-entry 0, priority 0
    // (0x10298830). The shipped PC file holds no entry at those ranks but one (M22), a line without a
    // voice, so nothing is heard (docs/gameplay/flow/dialogues.md 8)
    if (objectiveData.oasisRankVoice >= 0) {
        const PlayerManager* players = PlayerManager::instance();
        const u32 bank = players ? players->localizationMenuBank() : 0;
        OBJ* owner = bank ? g_ai_EngineInterface->objectGet(bank) : nullptr;

        if (DialogManager* dialogs = DialogManager::instance())
            dialogs->ownerPlay(owner, kMissionTextFile, false, objectiveData.oasisRankVoice, 0, 0);
    }

    markerApply(objectiveData, true);
    macroMapPlace(objectiveData, true);
}

// ---- The recap application ----

MissionRecap* MissionManager::recapApplication() const {
    // 0x102AABF0(21) on the AI manager's DRC manager
    const DRCManager* drcManager = DRCManager::instance();
    return drcManager ? dynamic_cast<MissionRecap*>(drcManager->applicationAt(MissionRecap::kApplication)) : nullptr;
}

void MissionManager::recapChanged() {
    // +0xB4's +0x13C := 0x101 (the stored pointer is the DRC manager's application, always the same)
    if (player_) {
        if (MissionRecap* recap = recapApplication()) recap->objectivesChanged();
    }
}

void MissionManager::testPlayerTake() { player_ = true; }

// ---- Validate, silence and reset (the scripts' calls) ----

bool MissionManager::validate(i32 missionID, i32 objectiveID) {
    // 0x102E71B0
    sound(kSoundValidation);

    s_mission* missionData = mission(missionID);
    if (!missionData) return false;

    s_objective* objectiveData = missionData->objective(objectiveID);
    if (!objectiveData || objectiveData->type != kPlainObjective) return false;

    if (!objectiveData->validated) {
        if (objectiveData->enumID == i32(missionData->objectives.size())) completionMask(*missionData);

        objectiveData->active = objectiveData->validated = true;
        recapChanged();
        missionLog(missionData->enumID, objectiveData->enumID, kLogValidated);

        // Each active player (0x102DBCF0 over the four slots, PM+0x10C8 + 8 × i set) gets the
        // objective's m_ScoreReward ("Objective reward": 0x10024280, 0x102A8160)
        if (ScoreManager* score = ScoreManager::instance()) {
            for (i32 slot = 0; slot < kPlayerSlots; slot++) {
                if (const PlayerManager* players = PlayerManager::instance(); players && players->player(u32(slot)))
                    score->awardPoints(slot, u32(objectiveData->scoreReward));
            }
        }
    }

    return true;
}

bool MissionManager::missionSilence(i32 missionID) {
    // 0x102E8650
    s_mission* missionData = mission(missionID);
    if (!missionData) return false;

    missionData->active = false;
    missionData->validated = true;

    for (s_objective& objectiveData : missionData->objectives) {
        objectiveData.active = false;
        objectiveData.validated = true;
        markerApply(objectiveData, false);
    }

    activeRemove(missionData);
    missionLog(missionData->enumID, kWholeMission, kLogValidatedInSilence);

    return true;
}

bool MissionManager::objectiveSilence(i32 missionID, i32 objectiveID) {
    // 0x102E8740
    s_mission* missionData = mission(missionID);
    if (!missionData) return false;

    s_objective* objectiveData = missionData->objective(objectiveID);
    if (!objectiveData) return false;

    objectiveData->active = false;
    objectiveData->validated = true;
    markerApply(*objectiveData, false);
    missionLog(missionData->enumID, objectiveData->enumID, kLogValidatedInSilence);

    if (missionData->validated) return true;

    bool allValidated = true;
    for (const s_objective& other : missionData->objectives) {
        if (!other.validated) {
            allValidated = false;
            break;
        }
    }

    missionData->active = !allValidated;
    missionData->validated = allValidated;

    if (allValidated) {
        activeRemove(missionData);
        missionLog(missionData->enumID, kWholeMission, kLogValidatedInSilence);
    }

    return true;
}

bool MissionManager::reset(i32 missionID) {
    // 0x102E7560
    s_mission* missionData = mission(missionID);
    if (!missionData || std::find(active_.begin(), active_.end(), missionData) == active_.end()) return false;

    // 0x102E74B0
    missionData->active = missionData->validated = false;
    for (s_objective& objectiveData : missionData->objectives) objectiveReset(objectiveData);

    activeRemove(missionData);
    missionLog(missionData->enumID, kWholeMission, kLogReset);

    return true;
}

void MissionManager::objectiveReset(s_objective& objectiveData) {
    // 0x102E74F0
    objectiveData.active = objectiveData.validated = false;
    markerApply(objectiveData, false);
    macroMapPlace(objectiveData, false);
}

// ---- The tests ----

bool MissionManager::missionActive(i32 id) {
    const s_mission* missionData = mission(id);
    return missionData && missionData->active;
}

bool MissionManager::missionValidated(i32 id) {
    const s_mission* missionData = mission(id);
    return missionData && missionData->validated;
}

bool MissionManager::macroMapObjective(i32 level) const {
    // 0x102E6E20
    for (const s_mission* missionData : active_) {
        for (const s_objective& objectiveData : missionData->objectives) {
            if (objectiveData.active && objectiveData.macroMapSector == level &&
                (missionData->enumID != kLettersMission || objectiveData.type == kPlainObjective))
                return true;
        }
    }

    return false;
}

bool MissionManager::objectiveActive(i32 missionID, i32 objectiveID) {
    const s_objective* objectiveData = objective(missionID, objectiveID);
    return objectiveData && objectiveData->active;
}

bool MissionManager::objectiveValidated(i32 missionID, i32 objectiveID) {
    const s_objective* objectiveData = objective(missionID, objectiveID);
    return objectiveData && objectiveData->validated;
}

// ---- The update's steps ----

void MissionManager::completionMask(const s_mission& missionData) {
    // 0x102E7C00: the profile's progression mask of the difficulty (2 survival, SM+0xAFE; else 0
    // casual, SM+0xAFD, or 1) gets the mission's bit (its index); on a change the mask set, the
    // profile's change count (+0xEBC) up, [I] the UbiServices progress ("chicken" / "normal" /
    // "survival" and the count of bits) not sent; the completion percentage goes to 0x1019F8A0, empty
    Universe* universe = Universe::instance();
    if (!universe) return;

    SaveManager& saves = universe->saves();
    u32 mode = kModeNormal;
    if (saves.survivorMode())
        mode = kModeSurvival;
    else if (saves.casual())
        mode = kModeCasual;

    const u32 mask = saves.progressionMask(mode);
    const u32 maskWithMission = mask | (1u << (u32(missionData.index) & kMissionBitMask));

    if (maskWithMission != mask) {
        saves.progressionMaskSet(mode, maskWithMission);
        saves.changed();
    }
}

bool MissionManager::objectiveDone(const s_objective& objectiveData) const {
    // 0x102E8240: with player 0 (PM+0x10C4, +0x10C8): a plain objective when validated; an item
    // objective when the player's actor (+0x44) and the inventory holds its item (0x101F6E30)
    const PlayerManager* players = PlayerManager::instance();
    Player* player = players ? const_cast<PlayerManager*>(players)->slot(0) : nullptr;
    if (!player) return false;

    if (objectiveData.type == kPlainObjective) return objectiveData.validated;
    if (objectiveData.type == kItemObjective && player->actor) return itemCount(objectiveData.itemType) != 0;

    return false;
}

void MissionManager::objectiveComplete(s_objective& objectiveData) {
    // 0x102E83F0
    if (!objectiveData.active) return;

    objectiveData.active = false;
    objectiveData.validated = true;
    missionLog(m_missions[size_t(objectiveData.missionIndex)].enumID, objectiveData.enumID, kLogCompleted);

    // 0x102E83F0 compares the list indices (+0x48/+0x4C), not the enum IDs.
    if (AchievementManager* achievements = AchievementManager::instance()) {
        if (objectiveData.missionIndex == 5 && objectiveData.index == 6) {
            achievements->award(kAchievementMission5Objective6);
        } else if (objectiveData.missionIndex == 7 && objectiveData.index == 6) {
            achievements->award(kAchievementMission7Objective6);
        } else if (objectiveData.missionIndex == 13 && objectiveData.index == 1) {
            achievements->award(kAchievementMission13Objective1);
        } else if (objectiveData.missionIndex == 15 && objectiveData.index == 1) {
            achievements->award(kAchievementMission15Objective1);
        } else if (objectiveData.missionIndex == 17 && objectiveData.index == 1) {
            achievements->award(kAchievementMission17Objective1);
        } else if (objectiveData.missionIndex == 19 && objectiveData.index == 1) {
            const Universe* universe = Universe::instance();
            const SaveManager* saves = universe ? &universe->saves() : nullptr;
            u32 achievement = kAchievementMission19Normal;

            if (saves && saves->survivorMode())
                achievement = kAchievementMission19Survival;
            else if (saves && saves->casual())
                achievement = kAchievementMission19Casual;
            achievements->award(achievement);
        }
    }

    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();

    entryAdd(kKindObjective, kPhaseValidated, objectiveData.missionIndex, objectiveData.index, 0.0f);
    recapChanged();
    markerApply(objectiveData, false);
    macroMapPlace(objectiveData, false);
}

void MissionManager::missionComplete(s_mission& missionData) {
    // 0x102E82C0
    missionData.active = false;
    missionData.validated = true;

    if (Universe* universe = Universe::instance()) universe->saves().missionsCapture();

    completionMask(missionData);
    missionEntryAdd(kPhaseValidated, missionData.index);
    recapChanged();
    missionLog(missionData.enumID, kWholeMission, kLogValidated);
    // (the AI director, DAT_10395FF4: 0x102E2950(2, -1), (1, 1), (4, the mission), (5, ...), 0x102E14E0,
    // (5, ...): [I] not mirrored)
}

bool MissionManager::missionStep(s_mission& missionData) {
    // 0x102E80D0: each active objective that's done completed, and the one it names activated after
    // its delay (the manager's when < 0); in mission 18 every time, the letters (seven of item 0x218)
    // activate objective 9; then whether every objective is validated
    for (s_objective& objectiveData : missionData.objectives) {
        if (!objectiveData.active || !objectiveDone(objectiveData)) continue;

        objectiveComplete(objectiveData);

        if (objectiveData.nextObjectiveEnumID != 0) {
            if (s_objective* next = missionData.objective(objectiveData.nextObjectiveEnumID)) {
                objectiveStart(*next, objectiveData.nextActivationDelay < 0.0f ? nextObjectiveActivationDelay_
                                                                               : objectiveData.nextActivationDelay);
            }
        }

        if (missionData.enumID == kLettersMission && itemCount(kLetterItemType) == kLetterCount) {
            if (s_objective* letters = missionData.objective(kLettersObjective)) {
                if (!letters->active && !letters->validated) objectiveStart(*letters, 0.0f);
            }
        }
    }

    for (const s_objective& objectiveData : missionData.objectives)
        if (!objectiveData.validated) return false;

    return true;
}

// ---- The update ----

void MissionManager::update(f32 dt) {
    // 0x102E8B50
    const GameFlow* flow = GameFlow::instance();
    if (!flow) return;

    // Only while the flow is in play: in play (0x20) and neither multiplayer (0x40), paused (0x10) nor
    // at a life's end (0x8)
    const u32 flags = flow->flags();
    if ((flags & GameFlow::kFlagMultiplayer) || !(flags & GameFlow::kFlagInPlay) ||
        (flags & (GameFlow::kFlagLifeEnd | GameFlow::kFlagPaused)))
        return;

    if (!reminderDone_) {
        if (u32(flow->mode() - kContinuedGameMode) < kContinuedGameModeCount) {
            // Fifteen frames in a row with no cinematic locking the players (0x10288DF0) or the
            // inputs (0x10288D60): the controls handed back, the reminder (0x102E72C0)
            const PlayerManager* players = PlayerManager::instance();
            if (!players || (!players->cinematicLocksPlayers() && !players->cinematicLocksInputs())) {
                if (++reminderFrames_ >= kReminderFrames) {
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

    // Ours (co-op): a guest's missions follow the host's (coopFollow), none of its own progress
    for (size_t i = 0; i < active_.size() && !CoopLink::guest();) {
        s_mission* missionData = active_[i];
        if (!missionStep(*missionData)) {
            i++;
            continue;
        }

        active_.erase(active_.begin() + i32(i));
        missionComplete(*missionData);

        if (missionData->nextMissionEnumID != 0 && missionData->nextMissionObjectiveEnumID != 0)
            activate(missionData->nextMissionEnumID, missionData->nextMissionObjectiveEnumID);
    }

    if (m_displayTree) treeDisplay();  // +0x64 m_displayTree: the debug display 0x102E61F0(dt, 1)
    displayUpdate(dt);
}

// ---- The Prepper's reminder ----

i32 MissionManager::reminderPick(bool activeOnly) {
    // 0x102E55C0 (the manager's DAT_1039602C: this one)
    i32 picked = -1;

    for (size_t i = 0; i < reminders_.size(); i++) {
        const ReminderEntry& reminder = reminders_[i];

        // The first entry without a mission is the default
        if (i == 0 && reminder.mission == 0) {
            picked = 0;
            continue;
        }

        s_mission* missionData = mission(reminder.mission);
        if (!missionData) continue;
        if (!(missionData->active || (!activeOnly && missionData->validated))) continue;

        if (reminder.objective == 0) {
            picked = i32(i);
            continue;
        }

        const s_objective* objectiveData = missionData->objective(reminder.objective);
        if (objectiveData && (objectiveData->active || (!activeOnly && objectiveData->validated))) picked = i32(i);
    }

    return picked;
}

void MissionManager::reminderPlay() {
    // 0x102E72C0 ("mission reminder list")
    const i32 picked = reminderPick(true);
    if (picked == -1 || reminders_[size_t(picked)].txdRank == -1) return;

    if (DialogManager* dialogs = DialogManager::instance())
        dialogs->ownerPlay(object, 0, false, reminders_[size_t(picked)].txdRank, 0, kReminderPriority);
}

}  // namespace Rabbids
