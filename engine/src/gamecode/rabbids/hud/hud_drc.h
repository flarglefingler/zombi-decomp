#pragma once

#include <array>
#include <memory>
#include <string>

#include "core/types.h"

// The HUD's GamePad part (the HUD's +0xD8: 0xEC bytes, constructor 0x10128A30, destructor
// 0x10128F90; no vtable or RTTI, so zd_): the commander's HUD elements on the GamePad's movies
// (FIRe's players 7, HUD_MENU_COMMANDER, and 2, HUD_COMMANDER) and the TV's (player 0), which the
// HUD's init makes when its +0xDD is set (0x1012F690: the single player's too). Its existence is
// what the DRC manager's readiness (0x102AB000) and the quest items' (0x10210C10) wait for.
// docs/gameplay/inventory.md 9.1. What's mirrored: the part and its elements as the constructor
// makes them; [I] its touch part (+0x00, 0x10128330 "dps_Commander_Touch"), its characters' part
// (+0x04, 0x10126BF0 with dps_Commander_PNJ, _Arrow, _Health), its lists (+0x60...+0x8C) and
// whatever runs it aren't (the multiplayer commander's).
namespace rabbids {

class zd_HudElement;

class zd_HudDrc {
public:
    // 0x10128A30 (the HUD's FIRe player, +0x90)
    explicit zd_HudDrc(u32 firePlayer);
    // 0x10128F90 (the HUD's 0x1012E190)
    ~zd_HudDrc();

    u32 firePlayer() const { return firePlayer_; }  // +0x90
    // Its elements by their place from +0x08 (3: +0x14, dps_healthBar), null past them
    zd_HudElement* element(size_t i) const { return i < elements_.size() ? elements_[i].get() : nullptr; }

    // The scanner's (rabbids/hud/hud_drc_scanner.cpp; docs/gameplay/scanner.md 6), on the TV HUD (FIRe's
    // player 4):
    // 0x1012A650: displayScannerEvent when one of its values changed (+0xB8..+0xD4)
    void scannerDisplay(bool shown, i32 progress, const std::string& name, const std::string& line1,
                        const std::string& line2, i32 icon, i32 level, i32 last);
    // 0x1012A790: its info line `index`, displayLootEvent when one of its values changed (+0xD8..+0xE8)
    void scannerLineDisplay(bool shown, i32 index, const std::string& text, i32 icon, bool flag);
    // 0x1012B170: scannerInitEvent with its four texts
    static void scannerInit(const std::string& a, const std::string& b, const std::string& c, const std::string& d);

private:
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
    std::array<std::unique_ptr<zd_HudElement>, 19> elements_;
    u32 firePlayer_ = 0;  // +0x90
};

}  // namespace rabbids
