#include "FIRe/EdgeAnchors.h"

#include <unordered_map>

// The table of HUD elements by instance name (EdgeAnchors.h). The names are the root children of HUD.feu (44D01C30), HUD_MENU
// (6E000CD9) and HUD_VIDEO (6E001D80) and two nested ones (the sniper's zoom labels); where each sits is in
// docs/after-finishing/widescreen.md 1.3. A name the table does not have is centred.

namespace LyN::FIRe {

namespace {

const std::unordered_map<std::string, Anchor>& table() {
    static const std::unordered_map<std::string, Anchor> anchors = {
        // HUD.feu: the left column of the screen
        {"mc_XP_Bar", Anchor::BottomLeft},
        {"mc_levelNr_player", Anchor::BottomLeft},
        {"mc_logLoot", Anchor::BottomLeft},
        {"mc_CCTV_Log", Anchor::BottomLeft},
        {"mc_logInfoMessage", Anchor::TopLeft},
        {"mc_missionRecap", Anchor::TopLeft},
        {"mc_debug", Anchor::TopLeft},

        // the right column
        {"mc_Weapon", Anchor::BottomRight},
        {"mc_skip", Anchor::BottomRight},
        {"mc_infoscore", Anchor::TopRight},
        {"mc_rebirth_message", Anchor::Right},
        {"mc_ammo", Anchor::TopRight},
        {"mc_battery", Anchor::TopRight},

        // the top
        {"mc_healthBar", Anchor::Top},
        {"mc_message_achievement", Anchor::Top},

        // the sniper's zoom labels, at the stage's left and right edges
        {"mc_X2", Anchor::Left},
        {"mc_X4", Anchor::Right},

        // the hit flash covers the screen; the scope's black surround covers it without stretching its circle
        {"mc_hit", Anchor::Cover},
        {"mc_sniper_scope", Anchor::Backdrop},

        // HUD_MENU: the pause menu's backdrop covers the window, its bands span it; the loading box is in the corner
        {"mc_1986", Anchor::Backdrop},
        {"instance93", Anchor::Backdrop},  // the wall behind the pause menu
        {"mc_description_bg", Anchor::SpanX},
        {"mc_buttons_bg", Anchor::SpanX},
        {"mc_loading", Anchor::TopRight},

        // HUD_VIDEO
        {"mc_skip_button", Anchor::BottomRight},
        {"mc_saving", Anchor::TopLeft},
    };

    return anchors;
}

}  // namespace

Anchor edgeAnchorOf(const std::string& instanceName) {
    if (instanceName.empty()) return Anchor::None;

    const auto& anchors = table();
    const auto found = anchors.find(instanceName);

    return found == anchors.end() ? Anchor::None : found->second;
}

}  // namespace LyN::FIRe
