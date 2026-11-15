#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

// rabbids::ScannerPickable (hash 0x6BCC1851, size 0xF0, registration 0x101E1900 over 0x282D6BD5,
// constructor 0x101E18E0 -> 0x101DED40, vtable 0x1033AD70): what the Prepper pad's scanner (the DRC
// manager's application 18, rabbids::APPAim in mode 3) detects and analyses. An object carries one
// (a door's _Scan AI, a CCTV hub's, a zombie's, a pickup's); its first update puts the object in the
// game manager's list (+0x4E8) the scanner reads, and its type (m_type) is classified once from the
// object's other AI instances (a door's locks, a pickup's item, a minimap objective). The scanner
// sets its state as it focuses, scans and analyses it, and runs the result of the analysis (a door's
// Prepper hack, the CCTV hubs). docs/gameplay/scanner.md.
namespace rabbids {

class Door;

class ScannerPickable : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ScannerPickable";
    static constexpr u32 kHash = 0x6BCC1851;

    // The types (m_type, +0x30) the code names (docs/gameplay/scanner.md 2)
    enum Type : i32 {
        kZombie = 1,
        kDefault = 2,
        kLoot = 0xB,
        kCctvHub = 0xC,
        kCctvHubAnalysed = 0xD,
        kDoor = 0x1A,
        kDestructible = 0x50,
        kDestructibleAlt = 0x51,
        kDoorHack = 0x52,
        kMiniMapObjective = 0x56,
    };

    // The states (+0xC8): 0 none, 1 detecting, 2 detected, 3 analysing, 4 analysed (not persistent),
    // 5 analysed
    enum State : i32 { kNone = 0, kDetecting = 1, kDetected = 2, kAnalysing = 3, kAnalysedOnce = 4, kAnalysed = 5 };

    // 0x101DED40 with the reflected fields (0x101E1900)
    explicit ScannerPickable(const reflx::View& values);
    ~ScannerPickable() override;

    // vt+0x10 (0x101E1880): the first update to come (+0xC0), no state, no application, the type to
    // classify (+0xCC), the save's restore to read (+0xD4), the timers and flags cleared
    void zd_Reset() override;

    // vt+0x1C (0x101E1350)
    void zd_Update(f32 dt) override;

    i32 type() const { return type_; }    // m_type (+0x30)

    // The scanner's HUD writes it (0x101DA670: a container's type by its m_lootType, else its own)
    void typeSet(i32 type) { type_ = type; }
    i32 messageLdType() const { return messageLdType_; }  // +0x34 m_messageLdType
    i32 textOasisId() const { return textOasisId_; }      // +0x38 m_Text_Oasis_ID
    i32 code() const { return code_; }                    // +0x3C m_Code
    bool mask(int i) const { return masks_[i]; }           // +0x48..+0x4B m_Mask_1000 .. m_Mask_0001
    i32 state() const { return state_; }  // +0xC8

    // 0x101E0800: the state; with `record`, for a CCTV hub or a blocker (types 0xC, 0xD and
    // 0x101DA430's) in state 0, 2, 4 or 5, the save's scanner record (0x101C0160)
    void stateSet(i32 state, bool record);

    // 0x101E0570: analysed (4 or 5)
    bool analysed() const { return state_ == kAnalysedOnce || state_ == kAnalysed; }

    // 0x101E05B0: detected or analysed for good (2 or 5), which a pickup that must be scanned waits
    // for (0x10169BB0)
    bool scanDone() const { return state_ == kDetected || state_ == kAnalysed; }

    // 0x101E0590: neither none nor in progress (not 0, 1 or 3)
    bool scanKnown() const { return state_ != kNone && state_ != kDetecting && state_ != kAnalysing; }

    // +0xC1: being scanned (the scanner's target while it scans, 0x101DBA40), which a jammer's death
    // also waits for
    bool scanning() const { return scanning_; }
    void scanningSet(bool on) { scanning_ = on; }

    // +0xC2: focused (the scanner's current target, 0x101DB380)
    bool focused() const { return focused_; }
    void focusedSet(bool on) { focused_ = on; }

    // 0x101E0890: unfocused: a scan in progress (1 or 3) dropped to none (0x101E0800(0, 1)) and +0xC1
    // cleared
    void focusRelease();

    // +0xC3: out of the scanner's candidates: its door opened (0x10155140 through 0x1001B0F0), a door
    // initially open whose analysis the save restored, a non-persistent one the scanner's close
    // retires (0x101D74B0); Exec_ResetScanState clears it
    bool retired() const { return retired_; }
    void retiredSet(bool on) { retired_ = on; }

    // 0x101E0620: +0xCC cleared, the type classified again at the next update (a door's
    // Exec_UnlockAll, Exec_Lock, Exec_RealLock)
    void typeRefresh() { classified_ = false; }

    // 0x101E1F90 (Exec_MiniMap_Objective_Set_Floor_ID's, through rabbids::MiniMap_Objective): the
    // minimap's floor (+0x7C set, +0x80)
    void floorSet(i32 floor) {
        useSpecificFloor_ = true;
        floor_ = floor;
    }

    bool useSpecificFloor() const { return useSpecificFloor_; }  // m_Use_Specific_MiniMap_Floor (+0x7C)
    i32 specificFloor() const { return floor_; }                  // m_Specific_MiniMap_Floor_ID (+0x80)

    // 0x101E0380 (a rabbids::NavGeometryGhost's start whose m_CCTV_Hub this is): the ghost's object
    // added to m_CCTVHubRelatedMiniMaps (+0x6C)
    void relatedMiniMapAdd(zd_OBJ* ghost);

    // 0x101E04B0 (the hub's analysis): each of m_CCTVHubRelatedMiniMaps' ghosts visible (0x1010BFE0(1));
    // with the players list, its current floor shown again (0x102DC030) with the reveal's blink
    // unless the analysis is the restored one's (+0xE7), and the floors changed (+0x1194)
    void relatedMiniMapsReveal();

    // --- Its marker on the TV (scanner_pickable_marker.cpp) ---
    // 0x101DF630 (the camera's frame end, through the game manager's 0x10289BA0): a scanned (detected
    // or analysed) thing marked in the player's view, a small glyph of its colour at its place, fading
    // out with the distance within the scanner's m_scannerDistanceDetection
    void worldMarker();
    bool worldMarkerDraw();  // the drawing: true when a glyph was shown

    // --- Its mark on the minimap (scanner_pickable_mark.cpp; docs/gameplay/minimap.md 5) ---
    // 0x101DF190 (its restored analysis, 0x101E1350; the scanner's analysis of a persistent one,
    // 0x101DBA40): the game manager's marker of `marked` (its own object for none) with the icon of its
    // type: a door 0x17 (none once analysed and open or not shown), the door hack none, a blocker 0xB, a
    // zombie 6 (a previous survivor's), 7 (nothing on it: `contents` below 1) or 5, a loot 0xE, a CCTV
    // camera 8, a hub 0xA, the messages 0x12 / 0x13 / 0x18, a container 4, an item 0xC, a destructible
    // 0x19, others 0xD
    void mark(zd_OBJ* marked, i32 contents, zd_OBJ* target, i32 floor, i32 targetFloor);

    // 0x101DF010: with the game manager, `marked`'s marker of `target` replaced (0x102893A0, 0x102889A0)
    void markAdd(i32 kind, zd_OBJ* marked, zd_OBJ* target, i32 floor, i32 targetFloor);

    // 0x101E0720 (a container closed emptied, a destructible's end): retired (+0xC3); with the game
    // manager, its object's zombie's (0x10049490) puppet's (vt+0xA4) marker out (0x102893A0)
    void retireUnmark();

    // 0x101DF420 (the minimap's floor test, 0x101EBAA0, for a pickable of another type than 1 and 0x50
    // without a floor): with the players list past its first second, the floor of its door's position
    // or of its point (0x102DAE30), found, its own (+0x7C set, +0x80)
    void minimapFloorFind();

    bool persistant() const { return persistant_; }               // m_persistant (+0xB8)
    f32 scanDuration() const { return scanDuration_; }              // m_ScanDuration (+0xB4)
    bool overrideMinDistance() const { return overrideMinDistance_; }  // +0x9C
    f32 minDistance() const { return minDistance_; }                 // m_minDistance (+0xA0)
    const std::vector<u32>& excludedObjects() const { return excludedObjects_; }  // +0xA4

    // +0xD0: the object's door (0x100A6800), found by the classification
    Door* door() const { return door_; }

    // 0x101E0000: the point the scanner aims at. With `local` and an m_TvMarkerLocalOffset longer
    // than 1 cm: the object's position + its X × the offset's x + its sight × y, z + its z; else the
    // object's position + X × m_horizontalOffset + sight × m_YOffset (negated for a door seen from
    // its back: `from` (not the zero vector) in front of the object's sight) + m_verticalOffset up
    core::Vec3 point(bool local, const core::Vec3& from) const;

    // 0x101DFB80: the analysis's result on `target` (the object the scanner analysed): false without
    // the scanner application or the game manager. docs/gameplay/scanner.md 4
    bool result(zd_OBJ* target);

    // 0x101DF500 (a CCTV camera's result): its hub (m_CCTVCameraHub) a scanner pickable not known (0, 1
    // or 3) whose related cameras are all known (0x101E0440): the hub's MiniMap_Objective (0x1001AFB0) on
    // the minimap's objectives (0x101E0630)
    void hubCheck();

    // 0x101E05D0: every active lock of the door armed for the Prepper's hack (0x1016D120)
    static void doorHackArm(Door& door);

    // 0x101E0520: the key cards a type-7 lock's item makes a code lock of (the scanner's type 0x16;
    // a failed card's text the hacking device's, the lock's update 0x1016C0C0)
    static bool cardCode(i32 item);

    // 0x101D5B10: a loot callback's container type (m_lootType) to the scanner's type: 1 → 0x1C, 2 / 9
    // (a zombie's body, the previous survivor's) → 1, 3 → 8, 4 → 6, 5 → 5, 6 → 0x1D, 7 → 7, 8 → 0x1B,
    // 10 → 0x21, 11 → 0x39, 12 → 0x55, 13 → 9, else 0
    static i32 lootScannerType(i32 lootType);

protected:
    // 0x101E08D0 (rabbids/gpe/scanner/scanner_pickable_type.cpp): the type, once (+0xCC)
    void classify();

    i32 type_ = 0;              // +0x30 m_type
    i32 messageLdType_ = 0;     // +0x34 m_messageLdType
    i32 textOasisId_ = 0;       // +0x38 m_Text_Oasis_ID
    i32 code_ = 0;              // +0x3C m_Code
    u32 codeDoor_ = 0;          // +0x40 m_CodeDoor
    bool masks_[4] = {};        // +0x48..+0x4B m_Mask_1000 .. m_Mask_0001
    u32 cctvCameraHub_ = 0;     // +0x4C m_CCTVCameraHub
    u32 fakeCctvCameraHub_ = 0; // +0x54 m_FakeCCTVCameraHub
    std::vector<u32> cctvHubRelatedCameras_;   // +0x5C m_CCTVHubRelatedCameras
    std::vector<u32> cctvHubRelatedMiniMaps_;  // +0x6C m_CCTVHubRelatedMiniMaps
    bool useSpecificFloor_ = false;  // +0x7C m_Use_Specific_MiniMap_Floor
    i32 floor_ = 0;                  // +0x80 m_Specific_MiniMap_Floor_ID
    f32 verticalOffset_ = 0;         // +0x84 m_verticalOffset
    f32 horizontalOffset_ = 0;       // +0x88 m_horizontalOffset
    f32 yOffset_ = 0;                // +0x8C m_YOffset
    core::Vec3 tvMarkerLocalOffset_; // +0x90 m_TvMarkerLocalOffset
    bool overrideMinDistance_ = false;  // +0x9C m_overrideMinDistance
    f32 minDistance_ = 0;               // +0xA0 m_minDistance
    std::vector<u32> excludedObjects_;  // +0xA4 m_excludedObjects
    f32 scanDuration_ = -1;             // +0xB4 m_ScanDuration
    bool persistant_ = false;           // +0xB8 m_persistant
    bool ldMarkedAndAnalyzed_ = false;  // +0xB9 m_LD_Marked_And_Analyzed

    // Run time
    bool firstUpdate_ = true;   // +0xC0
    bool scanning_ = false;     // +0xC1
    bool focused_ = false;      // +0xC2
    bool retired_ = false;      // +0xC3
    bool hasScanner_ = false;   // +0xC4: the DRC manager's application 18 found (0x102AABF0(0x12))
    i32 state_ = kNone;         // +0xC8
    bool classified_ = false;   // +0xCC
    Door* door_ = nullptr;      // +0xD0
    bool restoreRead_ = false;  // +0xD4
    f32 time_ = 0;              // +0xD8
    bool destructible_ = false; // +0xDC: a destructible's AI found (0x1004EA90)
    bool destructibleAlt_ = false;  // +0xE4
    bool restored_ = false;     // +0xE5: analysed by the data or the save, its result to run

    // +0xE6, +0xE7: set with a restored analysis (+0xE6: its marker without the grow, 0x101DF010, which
    // clears it; +0xE7: no reveal's blink, 0x101E04B0)
    bool flagE6_ = false, flagE7_ = false;
    bool markerShown_ = false;  // (the tools' row: the TV marker drew last frame)
};

}  // namespace rabbids
