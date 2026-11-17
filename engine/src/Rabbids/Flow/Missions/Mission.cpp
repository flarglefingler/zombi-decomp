#include "Rabbids/Flow/Missions/Mission.h"

#include <cstdio>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// Mission (source): two parts. First, the mission and objective records read from the data (s_mission,
// s_objective: names, activation and validation state, texts, the marker). Second, the MissionManager's recap
// banners: the queues of mission and objective changes shown on the HUD one at a time, and the debug tree
// (the manager's other code is in MissionManager.cpp). Spec: docs/gameplay/flow/scripts.md 5.1 and 5.2.
// Was: mission.cpp, mission_display.cpp (each part keeps its comments, addresses and markers).

namespace Rabbids {

s_objective::s_objective(const reflx::View& values) {
    // (the values, read by their names)
    enumID = enumValue(values, "m_enumID");
    nextObjectiveEnumID = enumValue(values, "m_nextObjectiveEnumID");
    nextActivationDelay = values.f32Field("m_nextObjectiveActivation_Delay").value_or(-1.0f);
    oasisRankText = values.i32Field("m_OasisRank_Text").value_or(-1);
    oasisRankVoice = values.i32Field("m_OasisRank_Voice").value_or(-1);
    oasisRankVoiceRebirth = values.i32Field("m_OasisRank_VoiceRebirth").value_or(-1);
    macroMapSector = values.i32Field("m_MacroMapSector").value_or(kMacroMapSectorNone);
    type = values.i32Field("m_type").value_or(0);
    itemType = values.i32Field("m_itemType").value_or(0);
    genericObjectiveType = values.i32Field("m_genericObjectiveType").value_or(0);
    scoreReward = i32(values.u32Field("m_ScoreReward").value_or(0));
    active = values.boolField("m_active").value_or(false);
    validated = values.boolField("m_validated").value_or(false);
    miniMapObjective = values.keyField("m_MiniMapObjective").value_or(0);
}

s_mission::s_mission(const reflx::View& values) {
    enumID = enumValue(values, "m_enumID");
    nextMissionEnumID = enumValue(values, "m_nextMissionEnumID");
    nextMissionObjectiveEnumID = enumValue(values, "m_nextMissionObjectiveEnumID");
    oasisRankName = values.i32Field("m_OasisRank_Name").value_or(-1);
    oasisRankDescription = values.i32Field("m_OasisRank_Description").value_or(-1);
    active = values.boolField("m_active").value_or(false);
    validated = values.boolField("m_validated").value_or(false);
    hasGenericObjective = values.boolField("m_HasGenericObjective_GetBackLostMissionItems").value_or(false);
    for (size_t i = 0, n = values.arraySize("m_objectives"); i < n; i++)
        objectives.emplace_back(values.element("m_objectives", i));
}

s_objective* s_mission::objective(i32 objectiveEnumID) {
    for (s_objective& candidate : objectives) {
        if (candidate.enumID == objectiveEnumID) return &candidate;
    }

    return nullptr;
}

// rabbids::MissionManager's recap banners (docs/gameplay/flow/scripts.md 5.2): the missions' and the
// objectives' changes queued (+0x8C missions, +0x9C objectives) and shown on the HUD's recap one at a
// time, a queue at a time (displayRecapSubEvent for a mission's line, displayRecapObjectiveEvent for
// an objective's, each "on", "validate", then "off" / "offToutNu" when its time is over).
namespace {
// The HUD's states (0x1012D9B0 / 0x1012DA40)
constexpr i32 kOn = 1;        // "on"
constexpr i32 kOff = 2;       // "off"
constexpr i32 kValidate = 3;  // "validate"
constexpr i32 kOffAll = 4;    // "offToutNu"

// A display entry's kind (DisplayEntry::kind, +0x00)
constexpr i32 kEntryMission = 0;    // a mission's banner
constexpr i32 kEntryObjective = 1;  // an objective's banner

// A display entry's phase (DisplayEntry::phase, +0x04); the order is the original's: 0 is the validation
constexpr i32 kPhaseValidation = 0;  // validated: its banner shows the validated line
constexpr i32 kPhaseActivation = 1;  // activated: its banner shows the new line
constexpr i32 kPhaseGoingOff = 2;    // its time is over: the banner goes off

// An objective's m_genericObjectiveType 1: the dead survivor's bag (the only generic objective shown, see entryAdd)
constexpr i32 kGenericObjectiveBag = 1;

// The time an entry that is superseded jumps to, so that its duration is over at once (0x102E7E50)
constexpr f32 kSkippedTime = 999.0f;

// The manager's sound kit items (0x102E7310) [I: the meaning, from the use: the recap opening, closing, and an
// objective's banner appearing]
constexpr i32 kSoundRecapOpen = 1;
constexpr i32 kSoundRecapClose = 2;
constexpr i32 kSoundObjectiveOn = 3;

// The banners start a second after the game flow's flag allows them (displayUpdate: the clock runs while the flag
// is set)
constexpr f32 kBannerStartDelay = 1.0f;

// The game flow's flag bit (GF+0x84) that lets the banner clock run [I: its meaning is not traced; the original
// tests the bit]
constexpr u32 kFlowFlagBannerClock = 1u;

// The manager's recap flags (+0x128): bit 0 the recap is shown
constexpr u32 kRecapShown = 1u;

// A line of the mission texts' file (0x102E6C80 / 0x102E6D20: 0x10010D10 with the player manager's
// menus' text owner, m_LocalizationMenuBank, its file 2, the rank, sub-rank 0)
constexpr i32 kMissionTextFileRank = 2;
constexpr i32 kMissionTextSubRank = 0;

std::string missionText(i32 rank) {
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct line;
    line.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    line.txtRank = kMissionTextFileRank;
    line.txdRank = rank;
    line.subRank = kMissionTextSubRank;

    return line.text();
}

void bannerLog(const MissionManager::DisplayEntry& entry, const char* event, i32 state, const std::string& text) {
    static const char* const kStates[] = {"", "on", "off", "validate", "offToutNu"};
    FlowEvent logged{FlowEvent::kBanner, entry.missionIndex, entry.objectiveIndex, state};
    std::snprintf(logged.text, sizeof logged.text, "%s %s \"%s\"", event, kStates[state], text.c_str());
    flowLogAdd(logged);
}
}  // namespace

std::string MissionManager::text(i32 rank) { return missionText(rank); }

void MissionManager::entryAdd(i32 kind, i32 phase, i32 missionIndex, i32 objectiveIndex, f32 delay) {
    // 0x102E7A60 (0x102E7B90: the kind, the phase and the duration: an objective's activation +0x74,
    // validation +0x78; a mission's +0x68, +0x6C)
    DisplayEntry entry;
    entry.kind = kind;
    entry.phase = phase;
    entry.time = 0;
    if (kind != kEntryMission) {
        entry.duration = phase == kPhaseActivation ? objectiveActivationDuration_ : objectiveValidationDuration_;
    } else {
        entry.duration = phase == kPhaseActivation ? missionActivationDuration_ : missionValidationDuration_;
    }

    entry.missionIndex = missionIndex;
    entry.objectiveIndex = objectiveIndex;
    entry.delay = delay;

    // An objective's entry: queued, unless the mission's generic objective is the only one shown; a validation
    // supersedes the same objective's activation still queued
    if (kind == kEntryObjective) {
        const s_mission& mission = m_missions[size_t(missionIndex)];
        if (mission.hasGenericObjective &&
            mission.objectives[size_t(objectiveIndex)].genericObjectiveType != kGenericObjectiveBag)
            return;
        if (phase == kPhaseValidation) {
            for (DisplayEntry& queued : objectiveEntries_) {
                if (queued.phase == kPhaseActivation && queued.missionIndex == missionIndex &&
                    queued.objectiveIndex == objectiveIndex)
                    queued.skip = true;
            }
        }

        objectiveEntries_.push_back(entry);

        return;
    }

    // A mission's entry: a validation supersedes the first activation of the same mission; the missions' queue
    // takes its turn when an activation finds it empty
    if (phase == kPhaseValidation && !missionEntries_.empty() && missionEntries_[0].phase == kPhaseActivation &&
        missionEntries_[0].missionIndex == missionIndex)
        missionEntries_[0].skip = true;
    showMissions_ = missionEntries_.empty() && phase == kPhaseActivation;
    missionEntries_.push_back(entry);
}

void MissionManager::missionEntryAdd(i32 phase, i32 missionIndex) {
    DisplayEntry entry;
    entry.kind = kEntryMission;
    entry.phase = phase;
    entry.missionIndex = missionIndex;
    entry.objectiveIndex = -1;
    if (phase == kPhaseActivation) {
        // 0x102E5FC0: the activation's (+0x68); +0xAC when the queue is empty
        entry.duration = missionActivationDuration_;
        showMissions_ = missionEntries_.empty();
    } else {
        // 0x102E82C0: the validation's (+0x6C), superseding the first activation of the mission; +0xAC
        // cleared
        entry.duration = missionValidationDuration_;
        if (!missionEntries_.empty() && missionEntries_[0].phase == kPhaseActivation &&
            missionEntries_[0].missionIndex == missionIndex)
            missionEntries_[0].skip = true;
        showMissions_ = false;
    }

    missionEntries_.push_back(entry);
}

bool MissionManager::entryStep(DisplayEntry& entry, f32 dt, Hud* hud, bool merged) {
    // 0x102E7E50
    // The start delay first: it runs down alone
    if (0.0f < entry.delay) {
        const f32 remaining = entry.delay - dt;
        entry.delay = -remaining < 0.0f ? remaining : 0.0f;
        return false;
    }

    // (the time runs while the game manager's HUD gauges show, 0x10288C10)
    const GameManager* gameManager = GameManager::instance();
    if (gameManager && gameManager->hudGaugesShown()) entry.time = entry.time + dt;
    if (entry.skip) entry.time = kSkippedTime;
    const bool over = entry.duration < entry.time;
    const bool validation = entry.phase == kPhaseValidation;
    if (validation) entry.validated = true;
    const bool off = entry.phase == kPhaseGoingOff;

    // The HUD's state of this step
    i32 state = kOn;
    if (entry.validated)
        state = off ? kOff : kValidate;
    else if (off)
        state = kOffAll;
    const bool showLine = entry.line || state != kOn;

    // The HUD's events due: the mission's line, the objective's line and the mission's line with it
    if (entry.send) {
        std::string text;
        bool hasText = false;
        if (entry.kind == kEntryMission) {
            if (showLine) {
                const s_mission* mission = missionAt(u32(entry.missionIndex));
                text = mission ? missionText(mission->oasisRankName) : std::string();
                hasText = !text.empty();
            }
        } else if (entry.kind == kEntryObjective) {
            const s_mission* mission = missionAt(u32(entry.missionIndex));
            const s_objective* objective = mission && u32(entry.objectiveIndex) < mission->objectives.size()
                                               ? &mission->objectives[size_t(entry.objectiveIndex)]
                                               : nullptr;
            const std::string objectiveText = objective ? missionText(objective->oasisRankText) : std::string();

            if (!objectiveText.empty() && hud) {
                hud->recapObjectiveDisplay(objectiveText, state);
                bannerLog(entry, "displayRecapObjectiveEvent", state, objectiveText);
                if (state == kOn) sound(kSoundObjectiveOn);
            }

            if (showLine) {
                text = mission ? missionText(mission->oasisRankName) : std::string();
                hasText = !text.empty();
                if (state == kOff || state == kOffAll)
                    state = kOffAll;
                else if (state == kOn || state == kValidate)
                    state = kOn;
            }
        }

        if (hasText && hud && (!merged || (state != kOff && state != kOffAll))) {
            hud->recapSubDisplay(text, state);
            bannerLog(entry, "displayRecapSubEvent", state, text);
        }
    }

    entry.send = false;

    // Its time over: going off (the deactivation's duration), unless it's going off already or
    // superseded, and (but a validation's) unless 0x102E6FF0 holds it (the DRC manager without a
    // backpack: an activation stays up until it's superseded)
    if (over && !off && !entry.skip && (validation || !bannerHeld())) {
        entry.time = 0;
        entry.phase = kPhaseGoingOff;
        entry.send = true;
        entry.duration = entry.kind == kEntryMission ? missionDeactivationDuration_ : objectiveDeactivationDuration_;
    }

    return entry.duration < entry.time;
}

namespace {
// The debug tree's layout (0x102E61F0): a title at the top, one line of the tree every kTreeLineStep
constexpr f32 kTreeStartY = 0.1f;
constexpr f32 kTreeLineStep = 0.06f;
constexpr f32 kTreeTitleX = 0.03f;
constexpr f32 kTreeMissionX = 0.09f;
constexpr f32 kTreeObjectiveX = 0.15f;

// The size of a line's UTF-8 text before it is widened for the engine's text display
constexpr size_t kTreeLineBufferSize = 512;
}  // namespace

void MissionManager::treeDisplay() {
    // 0x102E61F0(dt, 1) with m_displayTree (+0x64): the missions and their objectives as engine text,
    // from y = 0.1, 0.06 a line: a title (x 0.03), each mission (x 0.09, scale 0.8: green validated,
    // white active, grey otherwise) and its objectives (x 0.15, scale 0.6, the same colours), each with
    // its number and its line of the mission texts ("%d : %s"). Live on PC in retail whenever the
    // field is set (the data and the class defaults leave it 0); ZD_DEBUG_DISPLAYS=missiontree sets it
    // (The style strings are the engine text's codes: /S the scale, /C the colour as AARRGGBB: FF00FF00 green,
    // FFFFFFFF white, FF777777 grey.)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const auto line = [&](const char16_t* style, f32 x, f32 y, const char16_t* tag, i32 number,
                          const std::string& text) {
        const Gear::Vec3 at{x, y, 0};
        const i64 index = ai.STR_DisplayViewport_W(style, &at, 0, 0);
        ai.STR_InsText_W(index, -1, tag);
        char utf8[kTreeLineBufferSize];
        std::snprintf(utf8, sizeof(utf8), "%d : %s", number, text.c_str());
        std::u16string wide;
        for (const char* character = utf8; *character; ++character)
            wide += char16_t(static_cast<unsigned char>(*character));
        ai.STR_InsText_W(index, -1, wide.c_str());
    };

    f32 y = kTreeStartY;
    {
        const Gear::Vec3 at{kTreeTitleX, y, 0};
        ai.STR_DisplayViewport_W(u"/S1.5//CFFFFFFFF/MISSION MANAGER DEBUG DISPLAY", &at, 0, 0);
    }

    y += kTreeLineStep;
    for (size_t i = 0; i < m_missions.size(); ++i) {
        const s_mission& mission = m_missions[i];
        y += kTreeLineStep;
        const std::string text = missionText(mission.oasisRankName);

        // Validated: green; not active: grey (and its objectives not listed); active: white
        if (mission.validated) {
            line(u"/S0.8/", kTreeMissionX, y, u"/CFF00FF00/MISSION ", i32(i), text);
            continue;
        }

        if (!mission.active) {
            line(u"/S0.8/", kTreeMissionX, y, u"/CFF777777/MISSION ", i32(i), text);
            continue;
        }

        line(u"/S0.8/", kTreeMissionX, y, u"/CFFFFFFFF/MISSION ", i32(i), text);
        for (size_t j = 0; j < mission.objectives.size(); ++j) {
            const s_objective& objective = mission.objectives[j];
            y += kTreeLineStep;
            const std::string objectiveText = missionText(objective.oasisRankText);
            if (objective.validated)
                line(u"/S0.6//CFF00FF00/OBJECTIVE ", kTreeObjectiveX, y, u"", i32(j), objectiveText);
            else if (objective.active)
                line(u"/S0.6//CFFFFFFFF/OBJECTIVE ", kTreeObjectiveX, y, u"", i32(j), objectiveText);
            else
                line(u"/S0.6//CFF777777/OBJECTIVE ", kTreeObjectiveX, y, u"", i32(j), objectiveText);
        }
    }
}

void MissionManager::displayUpdate(f32 dt) {
    // 0x102E8B50's end
    // The banner clock runs while the game flow's flag is set, and the banners wait a second for it
    const GameFlow* flow = GameFlow::instance();
    if (!flow || !(flow->flags() & kFlowFlagBannerClock)) {
        bannerClock_ = 0;
        return;
    }

    bannerClock_ = bannerClock_ + dt;
    if (bannerClock_ <= kBannerStartDelay) return;
    Hud* hud = gameHud();  // 0x100241F0
    if (!hud) return;

    // The recap opens when a queue gets an entry and closes when both are empty
    const bool missions = !missionEntries_.empty();
    const bool objectives = !objectiveEntries_.empty();
    if (missions || objectives) {
        if (!(recapFlags_ & kRecapShown)) {
            recapFlags_ |= kRecapShown;
            hud->recapDisplay(1, 0);
            sound(kSoundRecapOpen);
        }
    } else if (recapFlags_ & kRecapShown) {
        recapFlags_ &= ~kRecapShown;
        hud->recapDisplay(0, 0);
        sound(kSoundRecapClose);
    }

    // The queue whose turn it is, or the other when it's empty
    // (The test stays one conditional expression: written as an if / else it compiled to other instructions.)
    if (showMissions_ ? !missions : !objectives) showMissions_ = !showMissions_;

    // The objectives' turn: its first entry steps; once over it leaves and the missions' turn follows. `merged`:
    // the objective's mission has its own banner next to it, so the mission's line is sent once
    if (!showMissions_) {
        if (!objectives) return;
        bool merged = missions && missionEntries_[0].missionIndex == objectiveEntries_[0].missionIndex;
        if (objectiveEntries_.size() > 1)
            merged = merged || objectiveEntries_[1].missionIndex == objectiveEntries_[0].missionIndex;
        if (entryStep(objectiveEntries_[0], dt, hud, merged)) {
            objectiveEntries_.erase(objectiveEntries_.begin());  // 0x102E9040
            showMissions_ = !showMissions_;
            if (!objectiveEntries_.empty()) objectiveEntries_[0].line = !merged;
            if (!missionEntries_.empty()) missionEntries_[0].line = !merged;
        }
    } else if (missions) {
        // The missions' turn, the same way round
        bool merged = objectives && missionEntries_[0].missionIndex == objectiveEntries_[0].missionIndex;
        if (missionEntries_.size() > 1)
            merged = merged || missionEntries_[1].missionIndex == missionEntries_[0].missionIndex;
        if (entryStep(missionEntries_[0], dt, hud, merged)) {
            missionEntries_.erase(missionEntries_.begin());
            showMissions_ = !showMissions_;
            if (!missionEntries_.empty()) {
                missionEntries_[0].line = !merged;
                if (missionEntries_[0].phase == kPhaseActivation) showMissions_ = true;
            }

            if (!objectiveEntries_.empty()) objectiveEntries_[0].line = !merged;
        }
    }
}

}  // namespace Rabbids
