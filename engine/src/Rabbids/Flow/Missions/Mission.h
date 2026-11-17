#pragma once

#include <vector>

#include "Gear/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// Mission (header): the mission manager's data (docs/gameplay/flow/scripts.md 5.1): a mission and its objectives,
// as rabbids::MissionManager's m_missions holds them. Their numbers (m_enumID) are data::EnumRef values,
// the save's ids; the scripts name them so. (m_name, the designers' label, isn't read: the debug
// display 0x102E61F0 shows the mission texts' lines.)
namespace Rabbids {

// An objective's m_MacroMapSector when it has none (the data's default; the map's application gets no place for
// it, MissionManager's macroMapPlace)
constexpr i32 kMacroMapSectorNone = 20;

// rabbids::s_objective (hash 0x8086E009, 0x50 bytes in memory)
struct s_objective {
    s_objective() = default;
    explicit s_objective(const reflx::View& values);

    i32 enumID = 0;                // +0x00 m_enumID
    i32 nextObjectiveEnumID = 0;   // +0x0C m_nextObjectiveEnumID: activated when this one is done
    f32 nextActivationDelay = -1;  // +0x14 m_nextObjectiveActivation_Delay (< 0: the manager's)
    i32 oasisRankText = -1;        // +0x18 m_OasisRank_Text: the HUD's line (the mission texts' file)
    i32 oasisRankVoice = -1;       // +0x1C m_OasisRank_Voice: the Prepper's line (-1 none)
    i32 oasisRankVoiceRebirth = -1;  // +0x20 m_OasisRank_VoiceRebirth
    i32 macroMapSector = kMacroMapSectorNone;  // +0x24 m_MacroMapSector (20: none)
    i32 type = 0;                  // +0x28 m_type: 0 a plain objective, 1 an item to get
    i32 itemType = 0;              // +0x2C m_itemType
    i32 genericObjectiveType = 0;  // +0x30 m_genericObjectiveType (1: the dead survivor's bag)
    i32 scoreReward = 0;           // +0x34 m_ScoreReward
    bool active = false;           // +0x38 m_active
    bool validated = false;        // +0x39 m_validated
    u32 miniMapObjective = 0;      // +0x3C m_MiniMapObjective: the map's marker object (the data's)

    // +0x3C at run time: the marker's object's reference, which its rabbids::MiniMap_Objective's start
    // writes (0x101F01E0)
    OBJRef* marker = nullptr;
    i32 missionIndex = 0;          // +0x48: its mission's place in m_missions (the init's)
    i32 index = 0;                 // +0x4C: its place in its mission's (the init's)
};

// rabbids::s_mission (hash 0x3674181A, 0x3C bytes in memory)
struct s_mission {
    s_mission() = default;
    explicit s_mission(const reflx::View& values);

    i32 enumID = 0;                       // +0x00 m_enumID
    i32 nextMissionEnumID = 0;            // +0x0C m_nextMissionEnumID: activated at its completion
    i32 nextMissionObjectiveEnumID = 0;   // +0x14 m_nextMissionObjectiveEnumID
    i32 oasisRankName = -1;               // +0x1C m_OasisRank_Name: the HUD's line
    i32 oasisRankDescription = -1;        // +0x20 m_OasisRank_Description
    bool active = false;                  // +0x24 m_active
    bool validated = false;               // +0x25 m_validated
    bool hasGenericObjective = false;     // +0x26 m_HasGenericObjective_GetBackLostMissionItems
    std::vector<s_objective> objectives;  // +0x28 m_objectives (data +0x2C, count +0x30)
    i32 index = 0;                        // +0x38: its place in m_missions (the init's)

    // 0x102E6DC0: the objective of that number, null for none
    s_objective* objective(i32 enumID);
};

}  // namespace Rabbids
