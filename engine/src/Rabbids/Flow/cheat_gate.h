#pragma once

namespace Rabbids {

class Puppet;
class PlayerManager;

// The DLL's tests of the developer cheats (docs/debug_features.md), each one a read of
// rabbids::Universe (DAT_10379E8C) and false while the flag is off, as it is in retail.

// 0x101242B0: m_CheatMode_God (+0x106B), or player 0's first-person puppet ignoring pafs (0x10273FC0)
bool cheatProtected(const Puppet* firstPerson);

// m_CheatMode_Buddha (+0x106C)
bool cheatBuddha();

// 0x101242B0 or +0x106C: what the grabs' and the fall's lethal tests ask together
bool cheatSpared(const Puppet* firstPerson);

// m_CheatMode_AmmoUnlimited (+0x1070), with the debug menu's object present (DAT_10379DEC +0x40:
// always, once BasicGlobal is made)
bool cheatAmmoUnlimited();

// m_CheatMode_StaminaUnlimited (+0x1074)
bool cheatStaminaUnlimited();

// m_CheatMode_Fly (+0x106F, 0x101242A0)
bool cheatFly();

// 0x100DD180: the controller's action 1 (the Xbox table's group 19, LB and RB together) held, and the Fly
// cheat on. It is the combination 0x100EC380 (the move input), 0x100E2350 (the scanner's key) and
// 0x100F1A90 / 0x10102830 (through it) test
bool cheatFlyHeld(const PlayerManager* controller);

}  // namespace Rabbids
