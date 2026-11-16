#include "Rabbids/UserInterface/Hud/hud_hit_screen.h"

#include "Rabbids/Library/interfaces.h"

namespace rabbids {

HudHitScreen::HudHitScreen(const std::string& dpsId, i32 frame, u32 player)
    : player_(player), dpsId_(dpsId), frame_(frame) {}

HudHitScreen::~HudHitScreen() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->playerActiveGet(player_)) {
        fire->movieElementRemove(player_, element_);
        element_ = -1;
    }
}

void HudHitScreen::update() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_)) return;
    fire->movieElementSetAlpha(player_, element_, alpha_);
    fire->movieElementSetVisible(player_, element_, (bits_ & 1) != 0);
    fire->movieElementGotoFrame(player_, element_, frame_, false);
}

void HudHitScreen::elementCreate() {
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->movieElementCreate(player_, dpsId_.c_str());
}

}  // namespace rabbids
