#pragma once

#include <array>
#include <memory>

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

private:
    // +0x08...+0x50 (param 2..0x14 as words): dps_sonarWave, dps_playerArrow, dps_player,
    // dps_healthBar, dps_missionRecap, dps_totoLockpick, dps_button_sonar, dps_button_sonar_jauge,
    // dps_logInfoMessage_container, dps_PowerUp_Activate, dps_SelectionScreen, dps_ConfirmButton,
    // dps_LevelUpButton, dps_XPBar, dps_levelNr_zombie, dps_text_level, dps_minimap_popup,
    // dps_drc_speedUp, dps_ordering
    std::array<std::unique_ptr<zd_HudElement>, 19> elements_;
    u32 firePlayer_ = 0;  // +0x90
};

}  // namespace rabbids
