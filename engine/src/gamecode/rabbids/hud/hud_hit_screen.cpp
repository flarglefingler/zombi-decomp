#include "rabbids/hud/hud_hit_screen.h"

#include "rabbids/interfaces.h"

namespace rabbids {

zd_HudHitScreen::zd_HudHitScreen(const std::string& dpsId, i32 frame, u32 player)
    : player_(player), dpsId_(dpsId), frame_(frame) {}

zd_HudHitScreen::~zd_HudHitScreen() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->zd_PlayerActiveGet(player_)) {
        fire->zd_MovieElementRemove(player_, element_);
        element_ = -1;
    }
}

void zd_HudHitScreen::update() {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_)) return;
    fire->movieElementSetAlpha(player_, element_, alpha_);
    fire->movieElementSetVisible(player_, element_, (bits_ & 1) != 0);
    fire->movieElementGotoFrame(player_, element_, frame_, false);
}

void zd_HudHitScreen::elementCreate() {
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->zd_MovieElementCreate(player_, dpsId_.c_str());
}

}  // namespace rabbids
