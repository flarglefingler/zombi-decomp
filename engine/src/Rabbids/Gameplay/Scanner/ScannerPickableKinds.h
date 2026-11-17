#pragma once

#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"

// ScannerPickableKinds (header): the one class of the scanner's pickable kinds that has a header of its own,
// rabbids::MiniMap_Objective (registered at 0x101F03C0, a ScannerPickable of type 0x56): a mission objective's marker
// on the minimap and on the TV. The file next to it, ScannerPickableKinds.cpp, also holds the parts of
// ScannerPickable that decide a pickable's type (0x101E08D0) and run its scan's result (0x101DFB80).
// Was: MiniMap_Objective.h.
// Docs: docs/gameplay/scanner.md 2 and 4, docs/gameplay/minimap.md.

namespace Rabbids {

// rabbids::MiniMap_Objective (hash 0x299AA557, size 0x118, registration 0x101F03C0 over
// rabbids::ScannerPickable, factory 0x101F0380 -> 0x101DED40, vtables 0x1033C368 / 0x1033C3BC): a
// mission objective's marker, the AI modifier the mission manager applies while its objective is
// active (m_MiniMapObjective, 0x1001AFB0). As a scanner pickable it's always analysed (type 0x56,
// 0x101E08D0) and in reach of the scanner. docs/gameplay/scanner.md 2.
class MiniMap_Objective final : public ScannerPickable {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap_Objective";
    static constexpr u32 kHash = 0x299AA557;

    // The objective number of the generic "get back the lost items" objective (m_objective_enumID, +0xF8): the
    // one the scanner marks on the TV (0x101DF630) and the lost-items test hides (hiddenByLostItems)
    static constexpr i32 kGetBackLostItemsObjective = 0xB;

    // 0x101F0380 with the reflected fields (0x101F03C0)
    explicit MiniMap_Objective(const reflx::View& values);

    // 0x101F03C0's methods (vt+0x28): ApplyOn_CB (0x101F00E0 -> 0x101F01B0) and ApplyOff_CB
    // (0x101F00B0 -> 0x101F0180)
    static void methodsRegister();

    // vt+0x18 (0x101F01E0): ApplyOn_CB and ApplyOff_CB hooked on its AI modifier's apply events
    // (0x14FFFF, 0x15FFFF; 0x1000B280); with the players list, on its minimap objectives
    // (0x101E0630); with the mission manager, its objective (0x102E6BB0 by
    // m_mission_enumID and m_objective_enumID) takes it as its marker (+0x3C, its object's reference)
    // and it's applied as the objective is active (+0x38) (without that objective, applied when the
    // manager's list +0x58 has m_objective_enumID, 0x102E6B00); without
    // the manager applied; its floor when it has one (+0x110: 0x101E1F90); its AI modifier applied or
    // not (MDF_ControlApplySet)
    void start() override;

    // ApplyOn_CB (0x101F01B0) / ApplyOff_CB (0x101F0180): with the players list, on its minimap
    // objectives (0x101E0630) / off them (0x101E11E0)
    void applyOn();
    void applyOff();

    // 0x101F0720: the floor (the scanner pickable's, 0x101E1F90, then +0x114, +0x110 set)
    void floorSet(i32 floor) {
        ScannerPickable::floorSet(floor);
        m_Specific_MiniMap_Floor_ID = floor;
        m_Use_Specific_MiniMap_Floor = true;
    }

    i32 missionEnumId() const { return m_mission_enumID; }      // m_mission_enumID (+0xF0)
    i32 objectiveEnumId() const { return m_objective_enumID; }  // m_objective_enumID (+0xF8)
    i32 icon() const { return m_icon; }                        // m_icon (+0x100)
    f32 circleRadius() const { return m_CircleRadius; }        // m_CircleRadius (+0x104)
    bool tvDisplayOn() const { return tvDisplayOn_; }         // mb_TV_Display_ON (+0x108)
    f32 tvDisplayZOffset() const { return m_TV_Display_Z_Offset; }  // m_TV_Display_Z_Offset (+0x10C)
    bool useObjectiveFloor() const { return m_Use_Specific_MiniMap_Floor; }  // +0x110

    // The test the minimap's icons (0x101E9F10), its floors' counts (0x101E9990) and the scanner's
    // candidates (0x101D8B20) make before showing the objective: the save manager has lost-items records
    // (0x101BCE00: its +0xBF8 count) and a mission with m_HasGenericObjective_GetBackLostMissionItems is
    // active (0x102E6C50), and the objective's own mission (0x102E6B40 by +0xF0) has the flag (+0x26),
    // and the objective is not number 0xB (+0xF8, the generic "get back the lost items" one): hidden
    bool hiddenByLostItems() const;
    i32 objectiveFloor() const { return m_Specific_MiniMap_Floor_ID; }          // +0x114

private:
    i32 m_mission_enumID = 0;          // +0xF0 m_mission_enumID (an enum reference)
    i32 m_objective_enumID = 0;        // +0xF8 m_objective_enumID
    i32 m_icon = 0;                   // +0x100 m_icon
    f32 m_CircleRadius = 0;           // +0x104 m_CircleRadius
    bool tvDisplayOn_ = false;       // +0x108 mb_TV_Display_ON
    f32 m_TV_Display_Z_Offset = 0;       // +0x10C m_TV_Display_Z_Offset
    bool m_Use_Specific_MiniMap_Floor = false; // +0x110 m_Use_Specific_MiniMap_Floor
    i32 m_Specific_MiniMap_Floor_ID = 0;         // +0x114 m_Specific_MiniMap_Floor_ID
};

}  // namespace Rabbids
