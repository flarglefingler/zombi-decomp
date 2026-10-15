#pragma once

// The script module's part of the world's reinit (docs/gameplay/flow/scripts.md, State across a
// world reinit).
namespace scr {

// 0x618D10, which WOR_Reinit's 0x601880(0) calls before the objects' reinit (0x601CF0): the STR
// store reset (0x518BA0 on 0xD94DA8) and the four SCR_MainActor slots zeroed. [I, T134] Its
// reinit counter (0xD32738), SF flag buffer (0x66EB90) and PHOTO table (0x4D9920) have no
// host part, its model reset (0x617B70) isn't mirrored, and its flagged-variable copy runs per
// SCR instance in the modifiers' reinit (scr::Runtime::reinitWorld).
void zd_WorldReinit();

}  // namespace scr
