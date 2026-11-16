// rabbids::MiniMap's floors: the player's floor and the HUD's floors' indicator (docs/gameplay/minimap.md 4.6).
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/Scanner/minimap_objective.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void MiniMap::floorsUpdate() {
    // 0x101E9990
    PlayerManager* pm = PlayerManager::instance();
    if (!pm) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 previous = floorIndex_;
    const core::Vec3 player = playerPos();

    // The player's floor (0x102DAE30) and its ID; its hub's floors' index of the player with a live hub
    pm->minimapFloorOf(player, &floorIndex_);
    const auto& floors = pm->minimapFloors();
    OBJ* hub = nullptr;
    if (floorIndex_ < floors.size()) {
        floorId_ = floors[floorIndex_].floor;
        hub = floors[floorIndex_].hub ? ai.SCR_ObjRefResolve(floors[floorIndex_].hub) : nullptr;
    } else {
        floorId_ = 0;
    }

    if (hub)
        pm->minimapFloorOf(player, &hubFloorIndex_, hub);
    else
        hubFloorIndex_ = 0;
    const GameManager* gm = GameManager::instance();
    HudDrc* hud = hudDrc();
    if (gm && !gm->hudGaugesShown()) {
        // The HUD hidden by a cinematic (0x10288C10): the indicator reset, to send again after
        if (hud) HudDrc::floorsReset();  // 0x1012A920
        floorsDirty_ = true;
        return;
    }

    // (The lowest, highest and range of the IDs asked, 0x102DA990 / 0x102DA900 / 0x102DAB00: unused)
    const i32 idCount = pm->minimapFloorCount();  // 0x102DAA20

    // The objectives on each floor: an objective's own floor (+0x110, +0x114), else its object's floor's
    // (0x102DAE30) rank (0x102D9040), at least 0. Not the ones the lost items leave out (the save
    // manager's +0xBF8 with the active mission of m_HasGenericObjective: all but the generic one 0xB's)
    std::array<i32, 6> counts{};
    for (const auto& entry : pm->minimapObjectives()) {
        const MiniMap_Objective* objective = entry.instance;
        OBJ* obj = entry.object ? ai.SCR_ObjRefResolve(entry.object) : nullptr;
        if (!objective || !obj) continue;  // [I] the DLL reads a gone object's position: none listed here
        if (objective->hiddenByLostItems()) continue;  // 0x101E9990: not counted
        i32 rank = 0;
        if (!objective->useObjectiveFloor()) {
            u32 index = 0;
            pm->minimapFloorOf(obj->posGet(), &index);
            if (index < floors.size()) rank = pm->minimapFloorRank(floors[index].floor);
        } else {
            rank = pm->minimapFloorRank(objective->objectiveFloor());
        }

        if (rank < 0) rank = 0;  // MTH_IntMax(0, rank)
        if (rank < 6) counts[size_t(rank)]++;  // ([I] a rank past 5 writes past the DLL's six: none in the data)
    }

    if (!pm->minimapFloorsChanged())
        for (size_t i = 0; i < 6; i++)
            if (counts[i] != floorObjectives_[i]) pm->minimapFloorsChangedSet(true);
    if (floorsDirty_) {
        pm->minimapFloorsChangedSet(true);
        floorsDirty_ = false;
    }

    if (floorIndex_ == previous && !pm->minimapFloorsChanged()) return;
    if (!hud) return;
    pm->minimapFloorsChangedSet(false);
    if (idCount < 2) {
        HudDrc::floorsReset();  // 0x1012A920
        minimapLog(11, object, idCount, -1);  // (tools)
        return;
    }

    // setZMinimapEvent (0x1012A240): at most six floors, the player's rank twice, the IDs (0x102DABC0);
    // then each floor's mark (0x1012A3A0): 0 without objectives, 1 on the player's floor, 2 another
    const std::vector<i32> ids = pm->minimapFloorList();
    const i32 rank = pm->minimapFloorRank(floorId_);
    HudDrc::floorsSet(idCount < 6 ? idCount : 6, rank, rank, ids);
    for (i32 i = 0; i < 6; i++) {
        floorObjectives_[size_t(i)] = counts[size_t(i)];
        const i32 mark = counts[size_t(i)] == 0 ? 0 : (rank != i ? 2 : 1);
        HudDrc::floorObjectiveSet(i, mark);
    }

    minimapLog(11, object, idCount, rank);  // (tools)
}

}  // namespace rabbids
