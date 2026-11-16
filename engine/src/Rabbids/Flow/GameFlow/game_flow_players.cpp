// The game flow's FIRe players (docs/formats/fire.md 7): which of FIRe's ten movie players run and
// draw, as the states switch them.

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

void GameFlow::firePlayersOff() {
    // 0x1019F8E0, from the direct start's enter (0x1019CF30): every one of FIRe's ten players
    // stopped (its movie's flag 4, vt+0x30), inactive (vt+0x20), flag 0x80 set (vt+0x1C), not drawn
    // (vt+0x28), its movie's flag 2 cleared (vt+0x3C); the mask of those on (+0x2C) cleared
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        for (u32 i = 0; i < 10; i++) {
            fire->movieRunSet(i, false);      // vt+0x30
            fire->playerActiveSet(i, false);  // vt+0x20
            fire->playerFlag80Set(i, true);   // vt+0x1C
            fire->playerDrawnSet(i, false);   // vt+0x28
            fire->movieFlag2Set(i, false);    // vt+0x3C
        }
    }

    firePlayers_ = 0;  // (+0x2C; +0x30 too)
}

void GameFlow::firePlayersSet(u32 mask) {
    // 0x101A0990: the players of the mask (& 0x3F6, or & 0x3D1 in the asymmetric multiplayer) drawn
    // and the others not (vt+0x28); those drawn also run (vt+0x30) and are active (vt+0x20). Only
    // when the mask changed. Each player off sets +0x35 and clears +0x38, each on clears +0x35: so
    // +0x35 is the last one's (player 9's), and the update steps the players off with
    // firePlayersStep while it's set
    mask &= (flags_ & kFlagMultiplayer) ? 0x3D1u : 0x3F6u;
    if (firePlayers_ == mask) return;
    firePlayers_ = mask;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    for (u32 i = 0; i < 10; i++) {
        const bool on = (mask >> i) & 1;
        if (fire) fire->playerDrawnSet(i, on);  // vt+0x28
        if (on) {
            firePlayersOffPending_ = false;
            if (fire) {
                fire->movieRunSet(i, true);      // vt+0x30
                fire->playerActiveSet(i, true);  // vt+0x20
            }
        } else {
            firePlayersOffPending_ = true;
            firePlayersOffFrames_ = 0;
        }
    }
}

void GameFlow::firePlayersStep() {
    // 0x101A0D00's: with +0x35, past two updates 0x101A0940 (each player's run, vt+0x30, and active,
    // vt+0x20, set to its bit of the mask), and the count (+0x38) on
    if (!firePlayersOffPending_) return;
    if (firePlayersOffFrames_ > 2)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            for (u32 i = 0; i < 10; i++) {
                const bool on = (firePlayers_ >> i) & 1;
                fire->movieRunSet(i, on);
                fire->playerActiveSet(i, on);
            }
    firePlayersOffFrames_++;
}

}  // namespace rabbids
