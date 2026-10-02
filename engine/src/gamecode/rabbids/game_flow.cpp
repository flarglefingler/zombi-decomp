#include "rabbids/game_flow.h"

#include "rabbids/managers/game_manager.h"
#include "rabbids/hud/hud.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
// [I] The flow's flags (+0x84) the HUD's part reads: bit 6, the asymmetric multiplayer, clear
constexpr bool kMultiplayer = false;
}  // namespace

zd_GameFlow& zd_GameFlow::instance() {
    static zd_GameFlow flow;
    return flow;
}

void zd_GameFlow::firePlayersOff() {
    // 0x1019F8E0
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        for (u32 i = 0; i < 10; i++) {
            fire->zd_MovieRunSet(i, false);      // vt+0x30
            fire->zd_PlayerActiveSet(i, false);  // vt+0x20
            fire->zd_PlayerFlag80Set(i, true);   // vt+0x1C
            fire->zd_PlayerDrawnSet(i, false);   // vt+0x28
            fire->zd_MovieFlag2Set(i, false);    // vt+0x3C
        }
    }
    firePlayers_ = 0;  // (+0x2C; +0x30 too)
}

void zd_GameFlow::firePlayersSet(u32 mask) {
    // 0x101A0990: only when the mask changed. (+0x35 and +0x38, cleared or set with each player,
    // aren't read here)
    mask &= kMultiplayer ? 0x3D1u : 0x3F6u;
    if (firePlayers_ == mask) return;
    firePlayers_ = mask;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    for (u32 i = 0; i < 10; i++) {
        const bool on = (mask >> i) & 1;
        fire->zd_PlayerDrawnSet(i, on);  // vt+0x28
        if (on) {
            fire->zd_MovieRunSet(i, true);      // vt+0x30
            fire->zd_PlayerActiveSet(i, true);  // vt+0x20
        }
    }
}

void zd_GameFlow::setupEnter() {
    // 0x1019E370 -> 0x1012F690 on the game manager's HUD (0x100241F0)
    if (zd_Hud* hud = zd_GameHud()) hud->init();
}

void zd_GameFlow::inGameEnter() {
    // 0x1019F280: [I] coming from state 0xC (the flow's previous state isn't kept here), with no
    // game manager or 0x10288C10 true (its +0x518 null, as here): the players of 0x3F7
    firePlayersSet(0x3F7);
    // Single player (the players list's +0x10E4 < 2, flag 6 clear): the HUD's start
    if (zd_Hud* hud = zd_GameHud()) hud->start();
}

void zd_GameFlow::inGameUpdate(f32 dt) {
    // 0x1019EFF0: with the AIManager, its game manager and its HUD
    if (zd_Hud* hud = zd_GameHud()) hud->update(dt);
}

}  // namespace rabbids
