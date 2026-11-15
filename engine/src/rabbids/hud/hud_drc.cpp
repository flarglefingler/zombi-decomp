#include "rabbids/hud/hud_drc.h"

#include "rabbids/hud/hud_element.h"

namespace rabbids {

zd_HudDrc::zd_HudDrc(u32 firePlayer) : firePlayer_(firePlayer) {
    // 0x10128A30: the elements (0x101252B0 with the dps id and FIRe's player), in the constructor's
    // order of making: +0x20, +0x24, +0x48, +0x08, +0x0C, +0x10, +0x14, +0x18, +0x1C, +0x28, +0x2C,
    // +0x30, +0x38, +0x34, +0x3C, +0x40, +0x44, +0x4C, +0x50
    struct Made {
        size_t slot;  // (offset − 8) / 4
        const char* dpsId;
        u32 player;
    };
    const Made made[] = {{6, "dps_button_sonar", 7},
                         {7, "dps_button_sonar_jauge", 7},
                         {16, "dps_minimap_popup", 7},
                         {0, "dps_sonarWave", 7},
                         {1, "dps_playerArrow", 7},
                         {2, "dps_player", 7},
                         {3, "dps_healthBar", 2},
                         {4, "dps_missionRecap", 2},
                         {5, "dps_totoLockpick", 2},
                         {8, "dps_logInfoMessage_container", 0},
                         {9, "dps_PowerUp_Activate", 0},
                         {10, "dps_SelectionScreen", 0},
                         {12, "dps_LevelUpButton", 0},
                         {11, "dps_ConfirmButton", 0},
                         {13, "dps_XPBar", 0},
                         {14, "dps_levelNr_zombie", 0},
                         {15, "dps_text_level", 0},
                         {17, "dps_drc_speedUp", 0},
                         {18, "dps_ordering", 0}};
    for (const Made& m : made) elements_[m.slot] = std::make_unique<zd_HudElement>(m.dpsId, m.player);
}

zd_HudDrc::~zd_HudDrc() = default;

}  // namespace rabbids
