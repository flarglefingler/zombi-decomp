#include "Rabbids/Flow/Cheats.h"

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Menus/debug_input.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Gear/Logging/DebugSwitches.h"

// Cheats (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   cheat_gate.cpp                 (no class of its own)
//   cheat_modes.cpp                (no class of its own)

namespace Rabbids {

namespace {
const CheatModes* modes() {
    const Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}
}  // namespace

bool cheatProtected(const Puppet* firstPerson) {
    // 0x101242B0: the flag, else player 0's first-person puppet ignoring pafs (0x10273FC0)
    const CheatModes* c = modes();
    if (c && c->god) return true;
    return firstPerson && firstPerson->pafImmune();
}

bool cheatBuddha() {
    const CheatModes* c = modes();
    return c && c->buddha;
}

bool cheatSpared(const Puppet* firstPerson) { return cheatProtected(firstPerson) || cheatBuddha(); }

bool cheatAmmoUnlimited() {
    // (DAT_10379DEC != 0 && [DAT_10379DEC + 0x40] != 0) && [DAT_10379E8C + 0x1070]
    const CheatModes* c = modes();
    return c && c->ammoUnlimited && BasicGlobal::instance();
}

bool cheatStaminaUnlimited() {
    const CheatModes* c = modes();
    return c && c->staminaUnlimited;
}

bool cheatFly() {
    const CheatModes* c = modes();
    return c && c->fly;
}

bool cheatFlyHeld(const PlayerManager* controller) {
    // 0x100DD180: the pad's slot isn't -1 ([I] always on PC, as the other pad tests) and the binding of
    // action 1 (the controller's +0x30) is held; then 0x101242A0
    if (!controller || !cheatFly()) return false;

    // (the host's key stands for LB + RB on a keyboard: T346 (10))
    return controller->held(1) || DebugInput::pressed(DebugInput::kFlyCombo);
}

CheatModes CheatModes::make(const reflx::View& values) {
    CheatModes c;

    // 0x1018F370 writes +0x106B, +0x106E..+0x1071 and +0x1072/+0x1073 as 0, +0x1081..+0x1084 as
    // 0, 1, 0, 1 and +0x108A as 0; the instance's values apply over the class defaults after it, and
    // the defaults (rabbids_Universe.rflxi) leave every flag off. The reflection fields of the
    // developer flags the DLL can read:
    const auto flag = [&](const char* name, bool& out) { out = values.boolField(name).value_or(out); };
    flag("m_DebugOptions_DisplayPlayerShakeCamChannels", c.displayPlayerShakeCamChannels);
    flag("m_DebugOptions_DisplayPlayerJumpRecord", c.displayPlayerJumpRecord);
    flag("m_DebugOptions_DisplayEngineSpeedFactorRequests", c.displayEngineSpeedFactorRequests);
    flag("m_CheatMode_God", c.god);
    flag("m_CheatMode_Buddha", c.buddha);
    flag("m_CheatMode_Invisible", c.invisible);
    flag("m_CheatMode_SwitchWeapon", c.switchWeapon);
    flag("m_CheatMode_Fly", c.fly);
    flag("m_CheatMode_AmmoUnlimited", c.ammoUnlimited);
    flag("m_CheatMode_ForcePerk", c.forcePerk);
    flag("m_CheatMode_AdrenalinUnlimited", c.adrenalinUnlimited);
    flag("m_CheatMode_DoubleSpeed", c.doubleSpeed);
    flag("m_CheatMode_StaminaUnlimited", c.staminaUnlimited);

    c.weaponXPLevel = values.i32Field("m_CheatMode_WeaponXPLevel").value_or(c.weaponXPLevel);
    c.drcUpgradeLevel = values.i32Field("m_CheatMode_DRCUpgradeLevel").value_or(c.drcUpgradeLevel);
    flag("m_DebugMode_EnemyCount", c.enemyCount);
    flag("m_DebugMode_FeedbackDisplay", c.feedbackDisplay);
    flag("m_DebugMode_HudDisplay", c.hudDisplay);
    flag("m_DebugMode_DrcDisplay", c.drcDisplay);
    flag("m_DebugMode_AllowBonus", c.allowBonus);
    flag("m_DebugMode_3Cs_DisplayLookAtHud", c.lookAtHud);
    flag("m_DebugMode_3Cs_DisplayPadMotionInfo", c.padMotionInfo);
    flag("m_DebugMode_DisplayWeaponsXP", c.weaponsXP);
    flag("m_DebugMode_DisplayDRC_Touch", c.drcTouch);
    flag("m_DebugMode_AnimTracker", c.animTracker);
    flag("m_DebugMode_DisplayScoreUpdates", c.scoreUpdates);
    flag("m_DebugMode_SprayPaintOffline", c.sprayPaintOffline);

    // (m_DebugMode_DisplayedMapping is a signed byte, -1 in the instance: off)
    c.displayedMapping = u8(values.u32Field("m_DebugMode_DisplayedMapping").value_or(0xFF) & 0xFF);

    // ZD_CHEATS / ZD_DEBUG_DISPLAYS: the words of docs/debug_features.md
    if (Gear::debugFeature(Gear::DebugFeature::Cheats)) {
        const auto& w = Gear::debugCheatWords();
        const auto has = [&](const char* word) { return Gear::debugWordHas(w, word); };
        c.god = c.god || has("god");
        c.buddha = c.buddha || has("buddha");
        c.invisible = c.invisible || has("invisible");
        c.switchWeapon = c.switchWeapon || has("switchweapon");
        c.fly = c.fly || has("fly");
        c.ammoUnlimited = c.ammoUnlimited || has("ammo");
        c.forcePerk = c.forcePerk || has("perk");
        c.adrenalinUnlimited = c.adrenalinUnlimited || has("adrenalin");
        c.doubleSpeed = c.doubleSpeed || has("speed");
        c.staminaUnlimited = c.staminaUnlimited || has("stamina");
        if (const i32 xp = Gear::debugWordValue(w, "xp"); xp >= 0) c.weaponXPLevel = xp > 4 ? 4 : xp;
        if (const i32 drc = Gear::debugWordValue(w, "drc"); drc >= 0) c.drcUpgradeLevel = drc > 5 ? 5 : drc;
    }

    if (Gear::debugFeature(Gear::DebugFeature::Displays)) {
        const auto& w = Gear::debugDisplayWords();
        const auto has = [&](const char* word) { return Gear::debugWordHas(w, word); };
        c.displayPlayerShakeCamChannels = c.displayPlayerShakeCamChannels || has("shakecam");
        c.displayPlayerJumpRecord = c.displayPlayerJumpRecord || has("jumprecord");
        c.displayEngineSpeedFactorRequests = c.displayEngineSpeedFactorRequests || has("speedfactor");
        c.enemyCount = c.enemyCount || has("enemycount");
        c.feedbackDisplay = c.feedbackDisplay || has("feedback");
        c.hudDisplay = c.hudDisplay || has("hud");
        c.drcDisplay = c.drcDisplay || has("drc");
        c.allowBonus = c.allowBonus || has("bonus");
        c.lookAtHud = c.lookAtHud || has("lookat");
        c.padMotionInfo = c.padMotionInfo || has("padmotion");
        c.weaponsXP = c.weaponsXP || has("weaponsxp");
        c.drcTouch = c.drcTouch || has("drctouch");
        c.animTracker = c.animTracker || has("anim");
        c.scoreUpdates = c.scoreUpdates || has("score");
        c.sprayPaintOffline = c.sprayPaintOffline || has("spray");
        if (Gear::debugWordHas(w, "mapping")) c.displayedMapping = 0;
    }

    return c;
}

}  // namespace Rabbids
