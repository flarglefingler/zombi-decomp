#include "Rabbids/Flow/Missions/Mission.h"

#include <cstdio>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"

// Mission (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   mission.cpp                    (no class of its own)
//   mission_display.cpp            (no class of its own)

namespace Rabbids {

s_objective::s_objective(const reflx::View& v) {
    // (the values, read by their names)
    enumID = enumValue(v, "m_enumID");
    nextObjectiveEnumID = enumValue(v, "m_nextObjectiveEnumID");
    nextActivationDelay = v.f32Field("m_nextObjectiveActivation_Delay").value_or(-1.0f);
    oasisRankText = v.i32Field("m_OasisRank_Text").value_or(-1);
    oasisRankVoice = v.i32Field("m_OasisRank_Voice").value_or(-1);
    oasisRankVoiceRebirth = v.i32Field("m_OasisRank_VoiceRebirth").value_or(-1);
    macroMapSector = v.i32Field("m_MacroMapSector").value_or(20);
    type = v.i32Field("m_type").value_or(0);
    itemType = v.i32Field("m_itemType").value_or(0);
    genericObjectiveType = v.i32Field("m_genericObjectiveType").value_or(0);
    scoreReward = i32(v.u32Field("m_ScoreReward").value_or(0));
    active = v.boolField("m_active").value_or(false);
    validated = v.boolField("m_validated").value_or(false);
    miniMapObjective = v.keyField("m_MiniMapObjective").value_or(0);
}

s_mission::s_mission(const reflx::View& v) {
    enumID = enumValue(v, "m_enumID");
    nextMissionEnumID = enumValue(v, "m_nextMissionEnumID");
    nextMissionObjectiveEnumID = enumValue(v, "m_nextMissionObjectiveEnumID");
    oasisRankName = v.i32Field("m_OasisRank_Name").value_or(-1);
    oasisRankDescription = v.i32Field("m_OasisRank_Description").value_or(-1);
    active = v.boolField("m_active").value_or(false);
    validated = v.boolField("m_validated").value_or(false);
    hasGenericObjective = v.boolField("m_HasGenericObjective_GetBackLostMissionItems").value_or(false);
    for (size_t i = 0, n = v.arraySize("m_objectives"); i < n; i++)
        objectives.emplace_back(v.element("m_objectives", i));
}

s_objective* s_mission::objective(i32 id) {
    for (s_objective& o : objectives)
        if (o.enumID == id) return &o;
    return nullptr;
}

// rabbids::MissionManager's recap banners (docs/gameplay/flow/scripts.md 5.2): the missions' and the
// objectives' changes queued (+0x8C missions, +0x9C objectives) and shown on the HUD's recap one at a
// time, a queue at a time (displayRecapSubEvent for a mission's line, displayRecapObjectiveEvent for
// an objective's, each "on", "validate", then "off" / "offToutNu" when its time is over).
namespace {
// The HUD's states (0x1012D9B0 / 0x1012DA40): 1 "on", 2 "off", 3 "validate", 4 "offToutNu"
constexpr i32 kOn = 1, kOff = 2, kValidate = 3, kOffAll = 4;

// A line of the mission texts' file (0x102E6C80 / 0x102E6D20: 0x10010D10 with the player manager's
// menus' text owner, m_LocalizationMenuBank, its file 2, the rank, sub-rank 0)
std::string missionText(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 2;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

void bannerLog(const MissionManager::DisplayEntry& e, const char* event, i32 state, const std::string& text) {
    static const char* const kStates[] = {"", "on", "off", "validate", "offToutNu"};
    FlowEvent f{FlowEvent::kBanner, e.missionIndex, e.objectiveIndex, state};
    std::snprintf(f.text, sizeof f.text, "%s %s \"%s\"", event, kStates[state], text.c_str());
    flowLogAdd(f);
}
}  // namespace

std::string MissionManager::text(i32 rank) { return missionText(rank); }

void MissionManager::entryAdd(i32 kind, i32 phase, i32 missionIndex, i32 objectiveIndex, f32 delay) {
    // 0x102E7A60 (0x102E7B90: the kind, the phase and the duration: an objective's activation +0x74,
    // validation +0x78; a mission's +0x68, +0x6C)
    DisplayEntry e;
    e.kind = kind;
    e.phase = phase;
    e.time = 0;
    e.duration = kind != 0 ? (phase == 1 ? objectiveActivationDuration_ : objectiveValidationDuration_)
                           : (phase == 1 ? missionActivationDuration_ : missionValidationDuration_);
    e.missionIndex = missionIndex;
    e.objectiveIndex = objectiveIndex;
    e.delay = delay;
    if (kind == 1) {
        const s_mission& m = m_missions[size_t(missionIndex)];
        if (m.hasGenericObjective && m.objectives[size_t(objectiveIndex)].genericObjectiveType != 1) return;
        if (phase == 0)
            for (DisplayEntry& k : objectiveEntries_)
                if (k.phase == 1 && k.missionIndex == missionIndex && k.objectiveIndex == objectiveIndex) k.skip = true;
        objectiveEntries_.push_back(e);

        return;
    }

    if (phase == 0 && !missionEntries_.empty() && missionEntries_[0].phase == 1 &&
        missionEntries_[0].missionIndex == missionIndex)
        missionEntries_[0].skip = true;
    showMissions_ = missionEntries_.empty() && phase == 1;
    missionEntries_.push_back(e);
}

void MissionManager::missionEntryAdd(i32 phase, i32 missionIndex) {
    DisplayEntry e;
    e.kind = 0;
    e.phase = phase;
    e.missionIndex = missionIndex;
    e.objectiveIndex = -1;
    if (phase == 1) {
        // 0x102E5FC0: the activation's (+0x68); +0xAC when the queue is empty
        e.duration = missionActivationDuration_;
        showMissions_ = missionEntries_.empty();
    } else {
        // 0x102E82C0: the validation's (+0x6C), superseding the first activation of the mission; +0xAC
        // cleared
        e.duration = missionValidationDuration_;
        if (!missionEntries_.empty() && missionEntries_[0].phase == 1 &&
            missionEntries_[0].missionIndex == missionIndex)
            missionEntries_[0].skip = true;
        showMissions_ = false;
    }

    missionEntries_.push_back(e);
}

bool MissionManager::entryStep(DisplayEntry& e, f32 dt, Hud* hud, bool merged) {
    // 0x102E7E50
    if (0.0f < e.delay) {
        const f32 d = e.delay - dt;
        e.delay = -d < 0.0f ? d : 0.0f;
        return false;
    }

    // (the time runs while the game manager's HUD gauges show, 0x10288C10)
    const GameManager* gm = GameManager::instance();
    if (gm && gm->hudGaugesShown()) e.time = e.time + dt;
    if (e.skip) e.time = 999.0f;
    const bool over = e.duration < e.time;
    const bool validation = e.phase == 0;
    if (validation) e.validated = true;
    const bool off = e.phase == 2;
    i32 state = kOn;
    if (e.validated)
        state = off ? kOff : kValidate;
    else if (off)
        state = kOffAll;
    const bool line = e.line || state != kOn;

    if (e.send) {
        std::string text;
        bool have = false;
        if (e.kind == 0) {
            if (line) {
                const s_mission* m = missionAt(u32(e.missionIndex));
                text = m ? missionText(m->oasisRankName) : std::string();
                have = !text.empty();
            }
        } else if (e.kind == 1) {
            const s_mission* m = missionAt(u32(e.missionIndex));
            const s_objective* o =
                m && u32(e.objectiveIndex) < m->objectives.size() ? &m->objectives[size_t(e.objectiveIndex)] : nullptr;
            const std::string ot = o ? missionText(o->oasisRankText) : std::string();

            if (!ot.empty() && hud) {
                hud->recapObjectiveDisplay(ot, state);
                bannerLog(e, "displayRecapObjectiveEvent", state, ot);
                if (state == kOn) sound(3);
            }

            if (line) {
                text = m ? missionText(m->oasisRankName) : std::string();
                have = !text.empty();
                if (state == kOff || state == kOffAll)
                    state = kOffAll;
                else if (state == kOn || state == kValidate)
                    state = kOn;
            }
        }

        if (have && hud && (!merged || (state != kOff && state != kOffAll))) {
            hud->recapSubDisplay(text, state);
            bannerLog(e, "displayRecapSubEvent", state, text);
        }
    }

    e.send = false;

    // Its time over: going off (the deactivation's duration), unless it's going off already or
    // superseded, and (but a validation's) unless 0x102E6FF0 holds it (the DRC manager without a
    // backpack: an activation stays up until it's superseded)
    if (over && !off && !e.skip && (validation || !bannerHeld())) {
        e.time = 0;
        e.phase = 2;
        e.send = true;
        e.duration = e.kind == 0 ? missionDeactivationDuration_ : objectiveDeactivationDuration_;
    }

    return e.duration < e.time;
}

void MissionManager::treeDisplay() {
    // 0x102E61F0(dt, 1) with m_displayTree (+0x64): the missions and their objectives as engine text,
    // from y = 0.1, 0.06 a line: a title (x 0.03), each mission (x 0.09, scale 0.8: green validated,
    // white active, grey otherwise) and its objectives (x 0.15, scale 0.6, the same colours), each with
    // its number and its line of the mission texts ("%d : %s"). Live on PC in retail whenever the
    // field is set (the data and the class defaults leave it 0); ZD_DEBUG_DISPLAYS=missiontree sets it
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const auto line = [&](const char16_t* style, f32 x, f32 y, const char16_t* tag, i32 number,
                          const std::string& text) {
        const Gear::Vec3 at{x, y, 0};
        const i64 index = ai.STR_DisplayViewport_W(style, &at, 0, 0);
        ai.STR_InsText_W(index, -1, tag);
        char utf8[512];
        std::snprintf(utf8, sizeof(utf8), "%d : %s", number, text.c_str());
        std::u16string wide;
        for (const char* p = utf8; *p; ++p) wide += char16_t(static_cast<unsigned char>(*p));
        ai.STR_InsText_W(index, -1, wide.c_str());
    };

    f32 y = 0.1f;
    {
        const Gear::Vec3 at{0.03f, y, 0};
        ai.STR_DisplayViewport_W(u"/S1.5//CFFFFFFFF/MISSION MANAGER DEBUG DISPLAY", &at, 0, 0);
    }

    y += 0.06f;
    for (size_t i = 0; i < m_missions.size(); ++i) {
        const s_mission& m = m_missions[i];
        y += 0.06f;
        const std::string text = missionText(m.oasisRankName);
        if (m.validated) {
            line(u"/S0.8/", 0.09f, y, u"/CFF00FF00/MISSION ", i32(i), text);
            continue;
        }

        if (!m.active) {
            line(u"/S0.8/", 0.09f, y, u"/CFF777777/MISSION ", i32(i), text);
            continue;
        }

        line(u"/S0.8/", 0.09f, y, u"/CFFFFFFFF/MISSION ", i32(i), text);
        for (size_t j = 0; j < m.objectives.size(); ++j) {
            const s_objective& o = m.objectives[j];
            y += 0.06f;
            const std::string otext = missionText(o.oasisRankText);
            if (o.validated)
                line(u"/S0.6//CFF00FF00/OBJECTIVE ", 0.15f, y, u"", i32(j), otext);
            else if (o.active)
                line(u"/S0.6//CFFFFFFFF/OBJECTIVE ", 0.15f, y, u"", i32(j), otext);
            else
                line(u"/S0.6//CFF777777/OBJECTIVE ", 0.15f, y, u"", i32(j), otext);
        }
    }
}

void MissionManager::displayUpdate(f32 dt) {
    // 0x102E8B50's end
    const GameFlow* flow = GameFlow::instance();
    if (!flow || !(flow->flags() & 1u)) {
        bannerClock_ = 0;
        return;
    }

    bannerClock_ = bannerClock_ + dt;
    if (bannerClock_ <= 1.0f) return;
    Hud* hud = gameHud();  // 0x100241F0
    if (!hud) return;
    const bool missions = !missionEntries_.empty();
    const bool objectives = !objectiveEntries_.empty();
    if (missions || objectives) {
        if (!(recapFlags_ & 1u)) {
            recapFlags_ |= 1u;
            hud->recapDisplay(1, 0);
            sound(1);
        }
    } else if (recapFlags_ & 1u) {
        recapFlags_ &= ~1u;
        hud->recapDisplay(0, 0);
        sound(2);
    }

    // The queue whose turn it is, or the other when it's empty
    if (showMissions_ ? !missions : !objectives) showMissions_ = !showMissions_;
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
        bool merged = objectives && missionEntries_[0].missionIndex == objectiveEntries_[0].missionIndex;
        if (missionEntries_.size() > 1)
            merged = merged || missionEntries_[1].missionIndex == missionEntries_[0].missionIndex;
        if (entryStep(missionEntries_[0], dt, hud, merged)) {
            missionEntries_.erase(missionEntries_.begin());
            showMissions_ = !showMissions_;
            if (!missionEntries_.empty()) {
                missionEntries_[0].line = !merged;
                if (missionEntries_[0].phase == 1) showMissions_ = true;
            }

            if (!objectiveEntries_.empty()) objectiveEntries_[0].line = !merged;
        }
    }
}

}  // namespace Rabbids
