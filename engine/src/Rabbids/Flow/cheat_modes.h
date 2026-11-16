#pragma once

#include "Gear/Core/Types.h"
#include "Rabbids/Reflection/Reflection.h"

namespace rabbids {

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
    u8 displayedMapping = 0xFF;        // +0x1086 (0x80 and up: off)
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

}  // namespace rabbids
