#include "rabbids/hud/hud_crosshair.h"

#include "rabbids/interfaces.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"

namespace rabbids {

namespace {
// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84: bits 6 and 12, the multiplayer's keyboard
// player) are taken as clear. The universe's +0x10D4 is read from its saved options.
constexpr bool kMultiplayerKeyboard = false;
bool universeHidesCrosshairs() {
    const Universe* u = Universe::instance();
    return u && u->saves().optionBool("noCrosshair", false);
}
}  // namespace

zd_Viseur::zd_Viseur(const std::string& dpsId, u32 player) : zd_Crosshair(player), dpsId_(dpsId) {}

zd_Viseur::~zd_Viseur() {
    // 0x101285B0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (element_ != -1 && fire && fire->zd_PlayerActiveGet(player_)) {
        fire->zd_MovieElementRemove(player_, element_);
        element_ = -1;
    }
}

void zd_Viseur::positionSet(f32 x, f32 y) {
    // 0x10128720
    x_ = x * 1280.0f;
    y_ = y * 720.0f;
}

void zd_Viseur::scaleSet(f32 x, f32 y, bool send) {
    // 0x101287A0
    scaleX_ = x;
    scaleY_ = y;
    bits_ = (bits_ & ~4u) | (send ? 4u : 0u);
}

void zd_Viseur::update(f32) {
    // 0x101287F0: while the element is valid, its place, the scale (with flag 4, or for the
    // multiplayer's keyboard player), the alpha (FIRe refuses 100, its default: outside 0-1), the
    // frame (+400 for the second set) stopped, and shown with flag 1 unless the universe hides it
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, element_)) return;
    fire->movieElementSetPosXY(player_, element_, x_, y_);
    if (kMultiplayerKeyboard || (bits_ & 4)) fire->movieElementSetScale(player_, element_, scaleX_, scaleY_);
    fire->movieElementSetAlpha(player_, element_, alpha_);
    fire->movieElementGotoFrame(player_, element_, (bits_ & 2) ? frame_ + 400 : frame_, false);
    fire->movieElementSetVisible(player_, element_, (bits_ & 1) && !universeHidesCrosshairs());
}

void zd_Viseur::elementCreate() {
    // 0x101289B0
    if (g_FIRe_FIRe_Interface) element_ = g_FIRe_FIRe_Interface->zd_MovieElementCreate(player_, dpsId_.c_str());
}

zd_ViseurDouble::zd_ViseurDouble(const std::string& dpsId, const std::string& subDpsId, u32 player)
    : zd_Viseur(dpsId, player), subDpsId_(subDpsId) {
    // 0x10128540
    kind_ = 2;
}

zd_ViseurDouble::~zd_ViseurDouble() {
    // 0x10128610 (then the base's)
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (subElement_ != -1 && fire && fire->zd_PlayerActiveGet(player_)) {
        fire->zd_MovieElementRemove(player_, subElement_);
        subElement_ = -1;
    }
}

void zd_ViseurDouble::update(f32 dt) {
    // 0x10128900: the base's, then the second element's place, scale and alpha
    zd_Viseur::update(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->isMovieElementValid(player_, subElement_)) return;
    fire->movieElementSetPosXY(player_, subElement_, subX_, subY_);
    fire->movieElementSetScale(player_, subElement_, subScaleX_, subScaleY_);
    fire->movieElementSetAlpha(player_, subElement_, subAlpha_);
}

void zd_ViseurDouble::elementCreate() {
    // 0x101289E0
    if (!g_FIRe_FIRe_Interface) return;
    element_ = g_FIRe_FIRe_Interface->zd_MovieElementCreate(player_, dpsId_.c_str());
    subElement_ = g_FIRe_FIRe_Interface->zd_MovieElementCreate(player_, subDpsId_.c_str());
}

}  // namespace rabbids
