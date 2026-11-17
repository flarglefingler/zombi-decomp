#pragma once

#include "Gear/Types.h"
#include "Rabbids/Reflection/Reflection.h"

// The developer cheats of the gamecode (header). The cheat gate is the group of free functions that the gamecode asks
// (cheatProtected, cheatBuddha, cheatSpared, cheatAmmoUnlimited, cheatStaminaUnlimited, cheatFly, cheatFlyHeld); each
// reads rabbids::Universe's developer flags and is false while its flag is off, as in retail. CheatModes holds those
// flags (the +0x1068..+0x108C block of rabbids::Universe) and builds them at the Universe's construction.
// Was: cheat_gate.h (no class of its own), cheat_modes.h (CheatModes).
// Specified in docs/debug_features.md.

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

// rabbids::Universe's developer flags, registered by 0x1018F890: m_DebugOptions_* (+0x1068..+0x106A),
// m_CheatMode_* (+0x106B..+0x107C) and m_DebugMode_* (+0x1080..+0x108C). The DLL's developer menus
// (Rabbids/UserInterface/Menus/Developer) flip them; retail never sets them (the class defaults,
// rabbids_Universe.rflxi, are all off, m_CheatMode_WeaponXPLevel and _DRCUpgradeLevel -1, and the
// instance only sets m_DebugMode_DisplayedMapping to 0xFF), so a normal run keeps every one off.
// ZD_CHEATS and ZD_DEBUG_DISPLAYS (Gear/Logging/DebugSwitches.h) switch them on from the start.
//
// Which of them the DLL reads outside the menus is traced in docs/debug_features.md: God and Buddha,
// m_CheatMode_AmmoUnlimited and _StaminaUnlimited, _Fly (the key combination's test only) and, of the
// displays, EnemyCount and FeedbackDisplay. The others are read by nothing but the menu that shows
// them.
struct CheatModes {
    // m_DebugMode_DisplayedMapping's value in the instance (-1 as a signed byte): off
    static constexpr u8 kDisplayedMappingOff = 0xFF;

    // m_DebugOptions_*
    bool displayPlayerShakeCamChannels = false;       // +0x1068
    bool displayPlayerJumpRecord = false;             // +0x1069
    bool displayEngineSpeedFactorRequests = false;    // +0x106A

    // m_CheatMode_*
    bool god = false;                  // +0x106B
    bool buddha = false;               // +0x106C
    bool invisible = false;            // +0x106D
    bool switchWeapon = false;         // +0x106E (the Cheat page sets it when it opens)
    bool fly = false;                  // +0x106F
    bool ammoUnlimited = false;        // +0x1070
    bool forcePerk = false;            // +0x1071
    bool adrenalinUnlimited = false;   // +0x1072
    bool doubleSpeed = false;          // +0x1073
    bool staminaUnlimited = false;     // +0x1074
    i32 weaponXPLevel = -1;            // +0x1078 (-1 inactive, 0..4)
    i32 drcUpgradeLevel = -1;          // +0x107C (-1 inactive, 0..5)

    // m_DebugMode_*
    bool enemyCount = false;           // +0x1080
    bool feedbackDisplay = false;      // +0x1081
    bool hudDisplay = false;           // +0x1082
    bool drcDisplay = false;           // +0x1083
    bool allowBonus = false;           // +0x1084
    bool lookAtHud = false;            // +0x1085 (m_DebugMode_3Cs_DisplayLookAtHud)
    u8 displayedMapping = kDisplayedMappingOff;  // +0x1086 (0x80 and up: off)
    bool padMotionInfo = false;        // +0x1087 (m_DebugMode_3Cs_DisplayPadMotionInfo)
    bool weaponsXP = false;            // +0x1088 (m_DebugMode_DisplayWeaponsXP)
    bool drcTouch = false;             // +0x1089 (m_DebugMode_DisplayDRC_Touch)
    bool animTracker = false;          // +0x108A
    bool scoreUpdates = false;         // +0x108B (m_DebugMode_DisplayScoreUpdates)
    bool sprayPaintOffline = false;    // +0x108C

    // 0x1018F370's constructor values, then the reflection values (the instance over the class
    // defaults), then the environment's lists
    static CheatModes make(const reflx::View& values);
};

}  // namespace Rabbids
