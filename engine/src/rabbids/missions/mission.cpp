#include "rabbids/missions/mission.h"

#include "rabbids/flow/key_by_mission.h"

namespace rabbids {

s_objective::s_objective(const reflx::View& v) {
    // (the values, read by their names)
    enumID = zd_EnumValue(v, "m_enumID");
    nextObjectiveEnumID = zd_EnumValue(v, "m_nextObjectiveEnumID");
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
    enumID = zd_EnumValue(v, "m_enumID");
    nextMissionEnumID = zd_EnumValue(v, "m_nextMissionEnumID");
    nextMissionObjectiveEnumID = zd_EnumValue(v, "m_nextMissionObjectiveEnumID");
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

}  // namespace rabbids
