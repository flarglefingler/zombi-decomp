#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::MissionRecap (hash 0xDDB1F074, size 0x190, registration 0x1020FB80, constructor
// 0x1020DE90, vtable 0x1033DD08; DRC_AppMissionRecap.obj, the DRC manager's application 21, of group
// 1: one of the backpack's carousel, "MY MISSIONS"): the GamePad's mission recap on FIRe's player 2
// (HUD_COMMANDER: the GamePad part's dps_missionRecap): the active missions as a list of items
// (missionItem_<n>, AddMissionRecapItemEvent), the selected one's name, description and objectives
// (updateMissionDescriptionEvent, updateRecapObjectiveDescriptionEvent) in a description that
// scrolls with the right stick or its scrollbar; W / S and the touch select. docs/gameplay/mission_recap.md.
namespace Rabbids {

class HudElement;

class MissionRecap final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::MissionRecap";

    // 0x1020DE90: the sound helper (0x1001CF80) and its list (one empty slot), the lists empty,
    // the elements dps_missionRecap_description (+0x168) and dps_missionRecap_scrollbar (+0x174)
    // on player 2, the scrollbar's zone none
    explicit MissionRecap(const reflx::View& values);
    ~MissionRecap() override;
    static constexpr i32 kApplication = 21;  // the DRC manager's table (+0x2A0)

    // The base's flags (+0xD0) the recap sets and clears: 1 done, 2 ready (DRCApplication::done, isReady)
    static constexpr u32 kFlagDone = 1;
    static constexpr u32 kFlagReady = 2;

    // A touch zone that isn't made: the controller's zone count, PlayerManager::kZones (0x80)
    static constexpr u32 kNoZone = 0x80;

    // The mission manager's write of +0x13C as 0x101 (0x102E71B0, 0x102E83F0, 0x102E82C0, 0x102E68E0): the
    // list to remake (+0x13D) and the description to send again (+0x13C)
    void objectivesChanged() {
        rebuilt_ = true;
        remake_ = true;
    }

    // vt+0x10 (0x1020FAD0): the base's, not ready (+0xD0's 2), the lists forgotten (their counts
    // 0: the items and zones aren't freed), the selection 0, rebuilt (+0x13C), the scrollbar's zone
    // none, the scroll 0
    void reset() override;

    // vt+0x1C (0x1020EF20, MissionRecap.cpp)
    void update(f32 dt) override;

    // vt+0x70 (0x1020EC30): the base's; on, +0x13D and the DRC manager's +0x6D8 cleared, its
    // elements shown, the description shown and placed at y 164, the scrollbar at
    // frame 1 with its zone; off, the description's place 0 and the zone freed
    void activeSet(bool on) override;

    // vt+0x80 (0x1020E330): the base's and the game's HUD: not done (+0xD0's 1), nothing shown yet,
    // the selection 0, rebuilt, the two elements made, the description's place and height read, the
    // sound helper on its object (0x10039B30, its list 0x10039B10), and with the HUD's GamePad part
    // switchMissionTypeEvent("1", "PRIMARY MISSIONS", "")
    bool ready() override;

    // vt+0x94 (0x1020E310): done (+0xD0's 1) and not ready (its 2): the readiness again
    void closingPhase(f32 dt) override {
        (void)dt;
        flags_ = (flags_ & ~kFlagReady) | kFlagDone;
    }

private:
    // MissionRecap.cpp
    // 0x1020E200: each item removed (RemoveMissionRecapItemEvent, with the HUD's GamePad part) and
    // deleted, the shown count 0, the zones freed, each objective line removed
    // (RemoveRecapObjectiveEvent)
    void clear();

    // 0x1020E4B0: the items of the active missions added (or the first removed when there are fewer),
    // laid out 81 apart, and when rebuilt the selected one's description and objective lines sent
    void listUpdate(f32 dt);

    SoundKitPlayer sounds_;                  // +0xD8 (0x1001CF80)
    SoundInstanceList soundList_;            // +0x11C (one slot, 0x10039B10 at the readiness)
    i32 field130_ = 0;                          // +0x130 (the reset's 0; [I] nothing reads it here)
    u32 shown_ = 0;                             // +0x134: the active missions the list holds
    u32 selection_ = 0;                         // +0x138
    bool rebuilt_ = true;                       // +0x13C: the description to send again
    bool remake_ = false;                       // +0x13D: the list to clear first
    std::vector<std::unique_ptr<HudElement>> items_;  // +0x144: missionItem_<n>
    std::vector<u32> zones_;                    // +0x154: each item's touch zone
    u32 lines_ = 0;                             // +0x160: the objective lines sent
    bool scrollDrag_ = false;                   // +0x164
    std::unique_ptr<HudElement> description_;  // +0x168 dps_missionRecap_description
    u32 scrollbarZone_ = kNoZone;                  // +0x170
    std::unique_ptr<HudElement> scrollbar_;  // +0x174 dps_missionRecap_scrollbar
    f32 lastStickY_ = 0;                        // +0x178
    i32 scrollFrame_ = 1;                       // +0x17C
    f32 contentHeight_ = 0;                     // +0x180
    f32 descriptionY_ = 0;                      // +0x184
    f32 scroll_ = 0;                            // +0x188: 0..172
    i32 field18C_ = 0;                          // +0x18C (the readiness's and the reset's 0)
};

}  // namespace Rabbids
