#pragma once

// The script module's part of the world's reinit (docs/gameplay/flow/scripts.md, State across a
// world reinit).
namespace LyN::Script {

// 0x618D10, which WOR_Reinit's 0x601880(0) calls before the objects' reinit (0x601CF0): the STR
// store reset (0x518BA0 on 0xD94DA8) and the four SCR_MainActor slots zeroed; its flagged-variable
// copy runs per SCR instance in the modifiers' reinit (scr::Runtime::reinitWorld). [I, T134] Not
// mirrored, as nothing shipped reads them: the call-link counter (0xD32738), the SF flag buffer
// (0x66EB90), the PHOTO table's reallocation (0x4D9920 on 0xD945A8) and the SCR_Universe
// model's reset (0x617B70(1) on 0xDA7350), whose model the shipped default.cfg doesn't load.
void worldReinit();

}  // namespace LyN::Script
