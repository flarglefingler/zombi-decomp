#include "Rabbids/Flow/Cheats.h"

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Gear/Logging/DebugSwitches.h"

// The developer cheats of the gamecode (source; CheatModes is described in Cheats.h). The cheat gate is the group of
// small tests the gamecode asks before it hurts the player, spends ammo or stamina, or reads the fly key combination:
// each one reads rabbids::Universe's CheatModes and is false while its flag is off, as in retail. CheatModes::make
// builds the flags at the Universe's construction: the class defaults, the instance's reflection values, then the
// environment's ZD_CHEATS and ZD_DEBUG_DISPLAYS words.
// Was: cheat_gate.cpp (no class of its own), cheat_modes.cpp (no class of its own).
// Specified in docs/debug_features.md.

namespace Rabbids {

namespace {

// The highest weapon XP level and DRC upgrade level the ZD_CHEATS words "xp" and "drc" may set (the ranges of the
// m_CheatMode_WeaponXPLevel and m_CheatMode_DRCUpgradeLevel flags: 0..4 and 0..5)
constexpr i32 kMaximumWeaponXPLevel = 4;
constexpr i32 kMaximumDrcUpgradeLevel = 5;

// The controller's action id that the fly key combination holds (LB and RB together, 0x100DD180)
constexpr i32 kFlyHeldAction = 1;

// m_DebugMode_DisplayedMapping is a signed byte: only its low byte is kept
constexpr u32 kByteMask = 0xFF;

const CheatModes* modes() {
    const Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}
}  // namespace

bool cheatProtected(const Puppet* firstPerson) {
    // 0x101242B0: the flag, else player 0's first-person puppet ignoring pafs (0x10273FC0)
    const CheatModes* cheats = modes();
    if (cheats && cheats->god) return true;
    return firstPerson && firstPerson->pafImmune();
}

bool cheatBuddha() {
    const CheatModes* cheats = modes();
    return cheats && cheats->buddha;
}

bool cheatSpared(const Puppet* firstPerson) { return cheatProtected(firstPerson) || cheatBuddha(); }

bool cheatAmmoUnlimited() {
    // (DAT_10379DEC != 0 && [DAT_10379DEC + 0x40] != 0) && [DAT_10379E8C + 0x1070]
    const CheatModes* cheats = modes();
    return cheats && cheats->ammoUnlimited && BasicGlobal::instance();
}

bool cheatStaminaUnlimited() {
    const CheatModes* cheats = modes();
    return cheats && cheats->staminaUnlimited;
}

bool cheatFly() {
    const CheatModes* cheats = modes();
    return cheats && cheats->fly;
}

bool cheatFlyHeld(const PlayerManager* controller) {
    // 0x100DD180: the pad's slot isn't -1 ([I] always on PC, as the other pad tests) and the binding of
    // action 1 (the controller's +0x30) is held; then 0x101242A0
    if (!controller || !cheatFly()) return false;

    // (the host's key stands for LB + RB on a keyboard: T346 (10))
    return controller->held(kFlyHeldAction) || DebugInput::pressed(DebugInput::kFlyCombo);
}

CheatModes CheatModes::make(const reflx::View& values) {
    CheatModes cheats;

    // 0x1018F370 writes +0x106B, +0x106E..+0x1071 and +0x1072/+0x1073 as 0, +0x1081..+0x1084 as
    // 0, 1, 0, 1 and +0x108A as 0; the instance's values apply over the class defaults after it, and
    // the defaults (rabbids_Universe.rflxi) leave every flag off. The reflection fields of the
    // developer flags the DLL can read:
    const auto flag = [&](const char* name, bool& out) { out = values.boolField(name).value_or(out); };
    flag("m_DebugOptions_DisplayPlayerShakeCamChannels", cheats.displayPlayerShakeCamChannels);
    flag("m_DebugOptions_DisplayPlayerJumpRecord", cheats.displayPlayerJumpRecord);
    flag("m_DebugOptions_DisplayEngineSpeedFactorRequests", cheats.displayEngineSpeedFactorRequests);
    flag("m_CheatMode_God", cheats.god);
    flag("m_CheatMode_Buddha", cheats.buddha);
    flag("m_CheatMode_Invisible", cheats.invisible);
    flag("m_CheatMode_SwitchWeapon", cheats.switchWeapon);
    flag("m_CheatMode_Fly", cheats.fly);
    flag("m_CheatMode_AmmoUnlimited", cheats.ammoUnlimited);
    flag("m_CheatMode_ForcePerk", cheats.forcePerk);
    flag("m_CheatMode_AdrenalinUnlimited", cheats.adrenalinUnlimited);
    flag("m_CheatMode_DoubleSpeed", cheats.doubleSpeed);
    flag("m_CheatMode_StaminaUnlimited", cheats.staminaUnlimited);

    cheats.weaponXPLevel = values.i32Field("m_CheatMode_WeaponXPLevel").value_or(cheats.weaponXPLevel);
    cheats.drcUpgradeLevel = values.i32Field("m_CheatMode_DRCUpgradeLevel").value_or(cheats.drcUpgradeLevel);
    flag("m_DebugMode_EnemyCount", cheats.enemyCount);
    flag("m_DebugMode_FeedbackDisplay", cheats.feedbackDisplay);
    flag("m_DebugMode_HudDisplay", cheats.hudDisplay);
    flag("m_DebugMode_DrcDisplay", cheats.drcDisplay);
    flag("m_DebugMode_AllowBonus", cheats.allowBonus);
    flag("m_DebugMode_3Cs_DisplayLookAtHud", cheats.lookAtHud);
    flag("m_DebugMode_3Cs_DisplayPadMotionInfo", cheats.padMotionInfo);
    flag("m_DebugMode_DisplayWeaponsXP", cheats.weaponsXP);
    flag("m_DebugMode_DisplayDRC_Touch", cheats.drcTouch);
    flag("m_DebugMode_AnimTracker", cheats.animTracker);
    flag("m_DebugMode_DisplayScoreUpdates", cheats.scoreUpdates);
    flag("m_DebugMode_SprayPaintOffline", cheats.sprayPaintOffline);

    // (m_DebugMode_DisplayedMapping is a signed byte, -1 in the instance: off)
    cheats.displayedMapping =
        u8(values.u32Field("m_DebugMode_DisplayedMapping").value_or(CheatModes::kDisplayedMappingOff) & kByteMask);

    // ZD_CHEATS / ZD_DEBUG_DISPLAYS: the words of docs/debug_features.md
    if (Gear::debugFeature(Gear::DebugFeature::Cheats)) {
        const auto& words = Gear::debugCheatWords();
        const auto has = [&](const char* word) { return Gear::debugWordHas(words, word); };
        cheats.god = cheats.god || has("god");
        cheats.buddha = cheats.buddha || has("buddha");
        cheats.invisible = cheats.invisible || has("invisible");
        cheats.switchWeapon = cheats.switchWeapon || has("switchweapon");
        cheats.fly = cheats.fly || has("fly");
        cheats.ammoUnlimited = cheats.ammoUnlimited || has("ammo");
        cheats.forcePerk = cheats.forcePerk || has("perk");
        cheats.adrenalinUnlimited = cheats.adrenalinUnlimited || has("adrenalin");
        cheats.doubleSpeed = cheats.doubleSpeed || has("speed");
        cheats.staminaUnlimited = cheats.staminaUnlimited || has("stamina");
        if (const i32 xpLevel = Gear::debugWordValue(words, "xp"); xpLevel >= 0)
            cheats.weaponXPLevel = xpLevel > kMaximumWeaponXPLevel ? kMaximumWeaponXPLevel : xpLevel;
        if (const i32 drcLevel = Gear::debugWordValue(words, "drc"); drcLevel >= 0)
            cheats.drcUpgradeLevel = drcLevel > kMaximumDrcUpgradeLevel ? kMaximumDrcUpgradeLevel : drcLevel;
    }

    if (Gear::debugFeature(Gear::DebugFeature::Displays)) {
        const auto& words = Gear::debugDisplayWords();
        const auto has = [&](const char* word) { return Gear::debugWordHas(words, word); };
        cheats.displayPlayerShakeCamChannels = cheats.displayPlayerShakeCamChannels || has("shakecam");
        cheats.displayPlayerJumpRecord = cheats.displayPlayerJumpRecord || has("jumprecord");
        cheats.displayEngineSpeedFactorRequests = cheats.displayEngineSpeedFactorRequests || has("speedfactor");
        cheats.enemyCount = cheats.enemyCount || has("enemycount");
        cheats.feedbackDisplay = cheats.feedbackDisplay || has("feedback");
        cheats.hudDisplay = cheats.hudDisplay || has("hud");
        cheats.drcDisplay = cheats.drcDisplay || has("drc");
        cheats.allowBonus = cheats.allowBonus || has("bonus");
        cheats.lookAtHud = cheats.lookAtHud || has("lookat");
        cheats.padMotionInfo = cheats.padMotionInfo || has("padmotion");
        cheats.weaponsXP = cheats.weaponsXP || has("weaponsxp");
        cheats.drcTouch = cheats.drcTouch || has("drctouch");
        cheats.animTracker = cheats.animTracker || has("anim");
        cheats.scoreUpdates = cheats.scoreUpdates || has("score");
        cheats.sprayPaintOffline = cheats.sprayPaintOffline || has("spray");
        if (Gear::debugWordHas(words, "mapping")) cheats.displayedMapping = 0;
    }

    return cheats;
}

}  // namespace Rabbids
