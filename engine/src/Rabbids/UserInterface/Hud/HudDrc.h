#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "Gear/Types.h"

// The HUD's GamePad part (the HUD's +0xD8: 0xEC bytes, constructor 0x10128A30, destructor
// 0x10128F90; no vtable or RTTI, so the name is ours): the commander's HUD elements on the GamePad's movies
// (FIRe's players 7, HUD_MENU_COMMANDER, and 2, HUD_COMMANDER) and the TV's (player 0), which the
// HUD's init makes when its +0xDD is set (0x1012F690: the single player's too). Its existence is
// what the DRC manager's readiness (0x102AB000) and the quest items' (0x10210C10) wait for.
// docs/gameplay/inventory.md 9.1. What's mirrored: the part and its elements as the constructor
// makes them; [I] its touch part (+0x00, 0x10128330 "dps_Commander_Touch"), its characters' part
// (+0x04, 0x10126BF0 with dps_Commander_PNJ, _Arrow, _Health), its lists (+0x60...+0x8C) and
// whatever runs it aren't (the multiplayer commander's).
namespace Rabbids {

class HudElement;

class HudDrc {
public:
    // 0x10128A30 (the HUD's FIRe player, +0x90)
    explicit HudDrc(u32 firePlayer);

    // 0x10128F90 (the HUD's 0x1012E190)
    ~HudDrc();

    u32 firePlayer() const { return firePlayer_; }  // +0x90

    // Its elements by their place from +0x08 (3: +0x14, dps_healthBar), null past them
    HudElement* element(size_t index) const { return index < elements_.size() ? elements_[index].get() : nullptr; }

    // The scanner's (Rabbids/UserInterface/Hud/HudDrc.cpp; docs/gameplay/scanner.md 6), on the TV HUD (FIRe's
    // player 4):
    // 0x1012A650: displayScannerEvent when one of its values changed (+0xB8..+0xD4)
    void scannerDisplay(bool shown, i32 progress, const std::string& name, const std::string& line1,
                        const std::string& line2, i32 icon, i32 level, i32 last);

    // 0x1012A790: its info line `index`, displayLootEvent when one of its values changed (+0xD8..+0xE8)
    void scannerLineDisplay(bool shown, i32 index, const std::string& text, i32 icon, bool flag);

    // 0x1012B170: scannerInitEvent with its four texts
    static void scannerInit(const std::string& text1, const std::string& text2, const std::string& text3,
                            const std::string& text4);

    // 0x1012B1B0: setScannerLightEvent(visible, state, "") on player 4, the numbers as "%d": HUD.feu's
    // setScannerLight shows or hides its blue light button (BLUE_LIGHT_BUTTON_CONTENT) at that frame
    static void scannerLight(i32 visible, i32 state);

    // The minimap's (Rabbids/UserInterface/Hud/HudDrc.cpp; docs/gameplay/minimap.md 4), on HUD_MENU_COMMANDER
    // (FIRe's player 7), the numbers as "%d" (DAT_10319260):
    // 0x10129E40 / 0x10129EB0 / 0x10129DD0: a marker's icon miniMap_%d (AddMiniMapItemEvent), an
    // objective's miniMapObj_%d or its arrow miniMapObjArrow_%d, a danger's miniMapDanger_%d (the last
    // three AddMiniMapObjectiveEvent), and its element (0x101252B0, player 7)
    static std::unique_ptr<HudElement> itemAdd(u32 index);
    static std::unique_ptr<HudElement> objectiveAdd(u32 index, bool arrow);
    static std::unique_ptr<HudElement> dangerAdd(u32 index);

    // 0x1012AE60 / 0x1012AEB0 / 0x1012AE10: their removal (RemoveMiniMapItemEvent,
    // RemoveMiniMapObjectiveEvent)
    static void itemRemove(u32 index);
    static void objectiveRemove(u32 index, bool arrow);
    static void dangerRemove(u32 index);

    // 0x1012A140: DisplayPopUpMinimapEvent (the GamePad's popup over a touched icon: its eleven values)
    //
    // The names are ours ([I]): after `shown` five (text, number) pairs, in the event's order; the minimap's
    // blanking sends empty texts and 0, 2, 2, 2, 2
    static void popupDisplay(bool shown, const std::string& text1, i32 value1, const std::string& text2, i32 value2,
                             const std::string& text3, i32 value3, const std::string& text4, i32 value4,
                             const std::string& text5, i32 value5);

    // 0x1012A240: setZMinimapEvent: the floors' indicator, `count` floors, the player's rank + 1 twice, the
    // six IDs (666 none)
    static void floorsSet(i32 count, i32 rank, i32 rank2, const std::vector<i32>& ids);

    // 0x1012A3A0: setZMinimapObjectiveEvent: floor `rank` + 1's objective mark (0 none, 1 the player's
    // floor, 2 another)
    static void floorObjectiveSet(i32 rank, i32 mark);

    // 0x1012A920: the indicator reset: setZMinimapEvent(7, 1, 7, 1, 1, 1, 1, 1, 1) and the six floors'
    // marks 0
    static void floorsReset();

    // Its elements (the constructor's): +0x08 dps_sonarWave, +0x0C dps_playerArrow, +0x10 dps_player,
    // +0x14 dps_healthBar, +0x20 dps_button_sonar, +0x24 dps_button_sonar_jauge, +0x48 dps_minimap_popup
    HudElement* sonarWave() const { return elements_[kSonarWave].get(); }
    HudElement* playerArrow() const { return elements_[kPlayerArrow].get(); }
    HudElement* playerIcon() const { return elements_[kPlayerIcon].get(); }

    // +0x14 dps_healthBar (the macro map's travel hides it)
    HudElement* healthBar() const { return elements_[kHealthBar].get(); }
    HudElement* buttonSonar() const { return elements_[kButtonSonar].get(); }
    HudElement* buttonSonarGauge() const { return elements_[kButtonSonarGauge].get(); }
    HudElement* minimapPopup() const { return elements_[kMinimapPopup].get(); }

    // 0x1012C310 (the HUD's start's last step, 0x1012CF70): its elements made (vt+0x14) in its order,
    // dps_logInfoMessage_container (+0x28) shown. [I] Its touch part's (0x10128490) and characters'
    // (0x10127FB0) starts aren't mirrored (the multiplayer commander's)
    void start();

    // The HUD's update's part in the campaign (0x10130020 with the game flags' bit 6 clear, 0x10130975):
    // +0x08, +0x20, +0x24, +0x48, +0x10, +0x0C, +0x14, +0x18 and +0x1C updated (vt+0x10). (With bit 6,
    // the multiplayer commander's 0x1012B280: [I] not mirrored)
    void update(f32 dt);

private:
    // The place of each element in elements_, in the constructor's order of listing (+0x08...+0x50: the slot is
    // (offset - 8) / 4; the elements' dps ids are listed at elements_)
    enum Slot : int {
        kSonarWave = 0,
        kPlayerArrow = 1,
        kPlayerIcon = 2,
        kHealthBar = 3,
        kMissionRecap = 4,
        kTotoLockpick = 5,
        kButtonSonar = 6,
        kButtonSonarGauge = 7,
        kLogInfoContainer = 8,
        kPowerUpActivate = 9,
        kSelectionScreen = 10,
        kConfirmButton = 11,
        kLevelUpButton = 12,
        kXpBar = 13,
        kLevelNumberZombie = 14,
        kTextLevel = 15,
        kMinimapPopup = 16,
        kSpeedUp = 17,
        kOrdering = 18,
        kElementCount = 19
    };

    struct ScannerShown {
        bool shown = false;
        i32 progress = 0;
        std::string name, line1, line2;
        i32 icon = 0, level = 0, last = 0;
        bool operator==(const ScannerShown&) const = default;
    };

    struct ScannerLine {
        bool shown = false;
        i32 index = 0;
        std::string text;
        i32 icon = 0;
        bool flag = false;
        bool operator==(const ScannerLine&) const = default;
    };

    ScannerShown scanner_;   // +0xB8 (the strings copied, where the DLL keeps their pointers)
    bool scannerSent_ = false;
    ScannerLine line_;       // +0xD8
    bool lineSent_ = false;

    // +0x08...+0x50 (param 2..0x14 as words): dps_sonarWave, dps_playerArrow, dps_player,
    // dps_healthBar, dps_missionRecap, dps_totoLockpick, dps_button_sonar, dps_button_sonar_jauge,
    // dps_logInfoMessage_container, dps_PowerUp_Activate, dps_SelectionScreen, dps_ConfirmButton,
    // dps_LevelUpButton, dps_XPBar, dps_levelNr_zombie, dps_text_level, dps_minimap_popup,
    // dps_drc_speedUp, dps_ordering
    std::array<std::unique_ptr<HudElement>, kElementCount> elements_;
    u32 firePlayer_ = 0;  // +0x90
};

}  // namespace Rabbids
