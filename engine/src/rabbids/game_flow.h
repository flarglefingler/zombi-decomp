#pragma once

#include "core/types.h"

// The game flow (the universe's +0x10CC: rabbids::Universe, DAT_10379E8C; 0x128 bytes made by
// 0x1019B040, a state machine of the game's states; no RTTI, so zd_), of which only the HUD's
// part is here: FIRe's players switched on and off, and the HUD's set-up, start and update in the
// states that do them. The flow itself isn't implemented: the tools run these at the play's start
// and every frame (abi/tools.h; docs/deviations.md T10, T34). docs/formats/fire.md 7.
namespace rabbids {

class zd_GameFlow {
public:
    // 0x1019F8E0, from the game's start (0x1019CF30): every one of FIRe's ten players stopped
    // (its movie's flag 4, vt+0x30), inactive (vt+0x20), flag 0x80 set (vt+0x1C), not drawn
    // (vt+0x28), its movie's flag 2 cleared (vt+0x3C); the mask of those on (+0x2C) cleared
    void firePlayersOff();
    // 0x101A0990: the players of the mask (& 0x3F6, or & 0x3D1 in the asymmetric multiplayer) drawn
    // and the others not (vt+0x28); those drawn also run (vt+0x30) and are active (vt+0x20)
    void firePlayersSet(u32 mask);
    // The set-up state's enter (0x1019E370): [I] of its work only the HUD's init (0x1012F690)
    void setupEnter();
    // The in-game state's (0x14) enter (0x1019F280): from state 0xC, the HUD's players switched on
    // (0x101A0990(0x3F7)), then the HUD's start (0x1012CF70) for single player
    void inGameEnter();
    // The in-game state's update (0x1019EFF0): first the game manager's HUD's update (0x10130020).
    // [I] The rest (the scripts' manager, the pads, the pause) isn't mirrored
    void inGameUpdate(f32 dt);

    // The flow (the universe's +0x10CC); [I] one, made on first use
    static zd_GameFlow& instance();

private:
    u32 firePlayers_ = 0;  // +0x2C
};

}  // namespace rabbids
