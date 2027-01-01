#include <bit>

#include "Rabbids/UserInterface/GamePad/DrcSmallApps.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayableActorHud.cpp: rabbids::PlayableActor's part of the HUD (it has no class of its own).
// It holds the hit screen's countdown, the HUD update that drives the three gauges (the health bar,
// the torch's battery, the weapon's ammunition) and the weapon level notice of the GamePad's
// application, the battery gauge's and the ammunition gauge's displays, and the HUD part of the
// actor's death. The gauges' state lives in PlayableActor (+0xDA0..+0xEAC) and the HUD is the game
// manager's (Rabbids/UserInterface/Hud/Hud.h); docs/formats/fire.md 7.5, docs/gameplay/firearms.md.
// Was: playable_actor_hud.cpp

namespace Rabbids {

// rabbids::PlayableActor's part of the HUD: the hit screen (0x100DFFD0), the gauges of its
// update (0x100E4220: the health bar, the torch's battery, the weapon's ammunition), the battery
// gauge's display (0x100E2AB0, from the torch's switch and beam), the ammunition's (0x100E2860 at
// the re-equip, 0x100E20C0 every frame) and its death's (0x100DD790). The HUD is the game
// manager's (Rabbids/UserInterface/Hud/Hud.h, FIRe's player 4). docs/formats/fire.md 7.5.
namespace {

constexpr u32 kHudPlayer = 4;  // the events' FIRe player (the TV's HUD.feu), as the DLL passes it
constexpr f32 kGaugeTime = 8.0f;  // 0x41000000: how long a gauge stays up after a change

// [I] The GamePad's applications (the managers' +0x5C: 0x102ABDD0, the application on show, or
// application 0xC's object, 0x101F6CA0) hold the gauges up while they show; they aren't mirrored:
// none shows
constexpr bool kGamePadShows = false;

// The DRC manager's application that shows the weapon level notice (0x102AABF0(0x17) -> 0x10210140)
constexpr i32 kWeaponLevelApplication = 0x17;

// The weapon level notice's kinds (0x10210140's fourth argument): none, "almost" (the kills to the next
// level are at most the application's step_Almost) and a level gained
constexpr i32 kLevelNoticeNone = 0;
constexpr i32 kLevelNoticeAlmost = 1;
constexpr i32 kLevelNoticeGained = 2;
constexpr f32 kLevelNoticeGainedDelay = 1.0f;  // the gained level's notice waits a second

// A HUD element's flags (+0x38, HudElement.h): the frame plays, the frame to send, the alpha to send
constexpr u32 kElementFramePlays = 4;
constexpr u32 kElementFrameToSend = 8;
constexpr u32 kElementAlphaToSend = 0x80;

// The hit screen's alpha per second left: 2/3 (0x1032AEBC)
constexpr f32 kHitScreenAlphaPerSecond = std::bit_cast<f32>(0x3F2AAAABu);  // 0.6666667

// The battery gauge's value per percent of charge: 1/99 (0x1032AEB4, in floats)
constexpr f32 kBatteryGaugePerPercent = std::bit_cast<f32>(0x3C257EB5u);  // 0.010101

// The health bar's frames run from 1 (full) to 100 (empty): 100 - ratio * 99
constexpr f32 kHealthBarFrameEmpty = 100.0f;
constexpr f32 kHealthBarFrameSpan = 99.0f;

// The size and the count the HUD's callers pass to formatW (0x102FDC20): a short argument (the "%d" or
// "0" and "1" strings, the "%f" of the battery) and a long one (the ammunition's three arguments)
constexpr size_t kShortArgumentSize = 8;
constexpr size_t kShortArgumentLength = 7;
constexpr size_t kLongArgumentSize = 0x10;
constexpr size_t kLongArgumentLength = 0xF;

// The weapon's machine state while it reloads (0x10013B30's test in 0x100E20C0)
constexpr i32 kWeaponStateReloading = 0xE;

// The weapon types (the DLL's m_WeaponType, +0x278): the player's hand-held weapons are 1..0x16; the bat
// (6) and the two more melee ones (0x15, 0x16) have no ammunition (the same names as the other files')
constexpr u32 kHandheldTypeCount = 0x16u;
constexpr i32 kWeaponTypeBat = 6;
constexpr i32 kWeaponTypeMelee15 = 0x15;
constexpr i32 kWeaponTypeMelee16 = 0x16;

// The ammunition gauge's icon frames by the weapon's type (0x100DF290). The types per icon are the DLL's;
// [I] the icon names are ours, from the weapons the types are (docs/gameplay/inventory.md: 1 the Browning,
// 2 the shotgun, 3 the sniper, 4 the crossbow, 13 the Desert Eagle, 14 the P226)
constexpr i32 kAmmoIconMelee = 0;     // types 0x13, 0x14
constexpr i32 kAmmoIconSniper = 1;    // types 3, 0x11, 0x12 [I]
constexpr i32 kAmmoIconCrossbow = 2;  // type 4
constexpr i32 kAmmoIconHandgun = 3;   // types 1, 0xD, 0xE [I]
constexpr i32 kAmmoIconShotgun = 4;   // types 2, 0xF, 0x10 [I]
constexpr i32 kAmmoIconOtherGun = 5;  // types 0xB, 0xC [I]
constexpr i32 kAmmoIconDefault = 6;   // every other type

void sendHudEvent(const char* name, std::initializer_list<std::string> args) {
    // The interface's vt+0xC (0x6E5540) to player 4
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[4] = {};
    u16 argCount = 0;
    for (const std::string& arg : args) argv[argCount++] = arg.c_str();
    g_FIRe_FIRe_Interface->eventCall(kHudPlayer, name, argCount, argv);
}

// The element's alpha set to 1 when it isn't (the inline form of 0x100E2420 the callers repeat)
void alphaOne(HudElement& element) {
    if (g_AIFunctionTable->MTH_FloatNullEpsilon(element.alpha() - 1.0f) != 0) return;
    element.flagsSet(element.flags() | kElementAlphaToSend);
    element.alphaSet(1.0f);
}

Hud* currentHud() {
    // DAT_1038D7B4 +0x44 -> +0x508 (the DLL reads through a null HUD; here nothing happens)
    return gameHud();
}

// The icon frame of the ammunition gauge for a weapon type (0x100DF290)
i32 ammoIconOf(i32 weaponType) {
    switch (weaponType) {
        case 1:
        case 0xD:
        case 0xE:
            return kAmmoIconHandgun;
        case 2:
        case 0xF:
        case 0x10:
            return kAmmoIconShotgun;
        case 3:
        case 0x11:
        case 0x12:
            return kAmmoIconSniper;
        case 4:
            return kAmmoIconCrossbow;
        case 0xB:
        case 0xC:
            return kAmmoIconOtherGun;
        case 0x13:
        case 0x14:
            return kAmmoIconMelee;
        default:
            return kAmmoIconDefault;
    }
}

// The weapon level application's notice of hudUpdate (0x100E4220, first part): without a weapon in use or
// its handling category (+0xDE0, +0x5A4 -1), (0, 1, the level kept, 0, 0); else the category's level
// (0x1019ABE0): above the kept one kind 2 with a second's delay, else kind 1 when the kills to the next
// (0x1019AC20) are at most the application's step_Almost, else 0; (1, the category, the level, the kind,
// the delay); the level kept (+0xE0C)
void weaponLevelNotice(APPWeaponLevel& levels, const Weapon_Entity* weapon, const Player* gamePlayer,
                       i32& weaponState) {
    const i32 category = weapon ? weapon->handlingCategory() : -1;
    if (category == -1) {
        levels.levelNotice(0, 1, weaponState, 0, 0.0f);
        return;
    }

    const i32 level = gamePlayer ? i32(gamePlayer->weaponLevel(u32(category))) : 0;
    i32 kind = u32(weaponState) < u32(level) ? kLevelNoticeGained : kLevelNoticeNone;

    if (kind == kLevelNoticeNone && gamePlayer && gamePlayer->weaponProgress(u32(category)) <= i32(levels.stepAlmost()))
        kind = kLevelNoticeAlmost;

    levels.levelNotice(1, category, level, kind, kind == kLevelNoticeGained ? kLevelNoticeGainedDelay : 0.0f);
    weaponState = gamePlayer ? i32(gamePlayer->weaponLevel(u32(category))) : 0;
}

// The state of the health bar that PlayableActor keeps (+0xDA0, +0xDA4, +0xDA9)
struct HealthBarState {
    f32& healthShown;  // the health at the bar's last change
    f32& timer;        // up for 8 s from a change, fading over the last second
    bool& held;        // held up last frame
};

// The health bar of hudUpdate (0x100E4220, second part): from a change of the health (or while the
// GamePad's application shows, or the health's ratio is at most m_healthbar_lowPercentage, 0.999: hurt at
// all), shown (hidden when dead, at once) at its frame, trunc(100 − ratio × 99) (frame 1 full, 100
// empty), alpha 1, for 8 s; otherwise its time counts down, its alpha follows it over the last second
// and it hides at 0. +0xDA9 holds it while the GamePad's application shows or the health itself (not its
// ratio: the DLL compares the health with the percentage) is at most it.
void healthBarStep(HudElement& bar, HealthBarState state, f32 health, f32 maxHealth, f32 lowPercentage, bool gamePad,
                   bool alive, f32 dt) {
    const f32 ratio = health / maxHealth;
    bool change = !(health == state.healthShown);  // ucomiss: unordered is a change

    if (!change && !state.held) {
        if (gamePad || lowPercentage >= ratio) {
            change = true;
        } else if (0.0f < state.timer) {
            const f32 timeLeft = state.timer - dt;
            state.timer = timeLeft;

            if (!(0.0f < timeLeft))
                bar.visibleSet(false);  // 0x10098A80(0)
            else if (!(1.0f < timeLeft))
                bar.alphaSetIfChanged(timeLeft);  // 0x100E2420
        }
    }

    if (change) {
        state.healthShown = health;
        state.timer = kGaugeTime;
        bar.visibleSet(alive);

        // 100 − ratio × 99 in floats, truncated (fistp with the rounding control's chop)
        const f32 frameValue = kHealthBarFrameEmpty - ratio * kHealthBarFrameSpan;
        const i32 frame = i32(frameValue);
        if (bar.frame() != frame || (bar.flags() & kElementFramePlays)) {
            bar.frameSet(frame);
            bar.flagsSet((bar.flags() & ~kElementFramePlays) | kElementFrameToSend);
        }

        alphaOne(bar);
        if (!alive) bar.update(0.0f);  // vt+0x10(0): sent at once
    }

    state.held = gamePad || lowPercentage >= health;
}

}  // namespace

bool PlayableActor::gamePlayerAlive() const {
    // 0x1019A350 (ECX = +0x328): the game player's actor (+0x44) with health (+0x1B4 > 0)
    return player_ && player_->actor && player_->actor->alive();
}

void PlayableActor::hitScreenUpdate(f32 dt) {
    // 0x100DFFD0: the time left counted down; with the HUD, the hit screen shown while some is left
    // (0x1012FCD0) at alpha time × 2/3 (0x1032AEBC) kept to 0..1 (0x1012FCB0)
    if (0.0f < hitScreenTimer_) hitScreenTimer_ = hitScreenTimer_ - dt;
    Hud* hud = currentHud();
    if (!hud) return;

    hud->hitScreenVisibleSet(0.0f < hitScreenTimer_);
    f32 alpha = hitScreenTimer_ * kHitScreenAlphaPerSecond;
    if (!(alpha >= 0.0f)) alpha = 0.0f;
    if (!(1.0f - alpha >= 0.0f)) alpha = 1.0f;
    hud->hitScreenAlphaSet(alpha);
}

void PlayableActor::hudUpdate(f32 dt) {
    // 0x100E4220. First, outside the versus modes (the game flags' bit 6, [I] 0: T18) and with the
    // DRC manager, the weapon level application's notice (0x102AABF0(0x17) -> 0x10210140; the step
    // weaponLevelNotice), then the three gauges below
    if (DRCManager* drc = DRCManager::instance()) {
        if (auto* weaponLevels = dynamic_cast<APPWeaponLevel*>(drc->applicationAt(kWeaponLevelApplication)))
            weaponLevelNotice(*weaponLevels, weaponInUse_, player_, weaponState_);  // (+0x328)
    }

    const GameManager* gameManager = GameManager::instance();
    if (!gameManager || !gameManager->hudGaugesShown()) return;  // 0x10288C10
    const bool gamePad = kGamePadShows;
    Hud* hud = currentHud();
    if (!hud) return;

    // The health bar (+0x4C)
    if (HudElement* bar = hud->element(Hud::kHealthBar)) {
        const f32 health = healthOf(false);    // 0x10255200(0)
        const f32 maxHealthNow = maxHealth();  // 0x10255240(0)
        const bool alive = gamePlayerAlive();  // (the DLL asks it on a change only; it has no effect)

#ifdef ZD_VR
        const bool shows = gamePad || handPad_;  // on the pad in the hand, as on the Wii U's
#else
        const bool shows = gamePad;
#endif
        healthBarStep(*bar, {healthShown_, healthBarTimer_, healthBarHeld_}, health, maxHealthNow,
                      m_healthbar_lowPercentage, shows, alive, dt);
    }

    // The battery gauge (+0x6C): held up while the battery is at most m_flashLight_BatterieMinToBlink
    // (10), the torch drains while off (+0xECD) or the GamePad's application shows: its display
    // (0x100E2AB0) when it starts, then setBatteryEvent every frame. Otherwise, once it's let go,
    // 8 s more, then setBatteryEvent every frame while time is left (its alpha following the last
    // second), and displayBatteryEvent("0") when it runs out.
    if (HudElement* gauge = hud->element(Hud::kBatteryIndicator)) {
        bool send = true;
        if (m_flashLight_BatterieMinToBlink >= battery_ || drainWhileOff_ || gamePad) {
            if (!batteryHeld_) {
                batteryHeld_ = true;
                batteryDisplay();
            }
        } else if (batteryHeld_) {
            batteryHeld_ = false;
            batteryTimer_ = kGaugeTime;
            send = false;
        } else if (!(0.0f < batteryTimer_)) {
            send = false;
        } else {
            const f32 timeLeft = batteryTimer_ - dt;
            batteryTimer_ = timeLeft;
            if (!(0.0f < timeLeft)) {
                // L"0" (0x10318D1C)
                sendHudEvent("displayBatteryEvent", {formatW(kShortArgumentSize, kShortArgumentLength, "0")});
                send = false;
            } else if (!(1.0f < timeLeft)) {
                gauge->alphaSetIfChanged(timeLeft);  // 0x100E2420
            }
        }

        if (send) {
            // 1 − battery × 0.010101 (0x1032AEB4, 1/99 in floats), "%f" into (8, 7)
            const f32 used = 1.0f - battery_ * kBatteryGaugePerPercent;
            sendHudEvent("setBatteryEvent", {formatW(kShortArgumentSize, kShortArgumentLength, "%f", f64(used))});
        }
    }

    // The ammunition gauge (+0x70): with the GamePad's application newly up, its display
    // (0x100E2860, +0xE0A set), else the frame's update (0x100E20C0); then, without the GamePad's
    // and not low, its time counts down: its alpha over the last second, displayAmmoEvent("0") at 0
    if (HudElement* ammo = hud->element(Hud::kAmmoIndicator)) {
        if (gamePad && !ammoGamePad_) {
            ammoDisplay();
            weaponReEquipped_ = true;
        } else {
            ammoUpdate();
        }

        ammoGamePad_ = gamePad;
        if (!gamePad && !ammoLow_ && 0.0f < ammoTimer_) {
            const f32 timeLeft = ammoTimer_ - dt;
            ammoTimer_ = timeLeft;
            if (!(0.0f < timeLeft)) {
                sendHudEvent("displayAmmoEvent", {formatW(kShortArgumentSize, kShortArgumentLength, "0")});
                return;
            }

            if (!(1.0f < timeLeft)) ammo->alphaSetIfChanged(timeLeft);
        }
    }
}

void PlayableActor::batteryDisplay() {
    // 0x100E2AB0: with the gauge (+0x6C), displayBatteryEvent(alive, state): 1 off, 2 the low beam,
    // 3 the high beam or the drain while off (+0xECD); its alpha 1; up for 8 s (+0xEA8)
    Hud* hud = currentHud();
    HudElement* gauge = hud ? hud->element(Hud::kBatteryIndicator) : nullptr;
    if (!gauge) return;

    // L"1" 0x10318CF8 / L"0" 0x10318D1C
    const std::string alive = formatW(kShortArgumentSize, kShortArgumentLength, gamePlayerAlive() ? "1" : "0");
    const i32 state = drainWhileOff_ ? 3 : (m_displayFlashLight ? (highBeam_ ? 3 : 2) : 1);
    sendHudEvent("displayBatteryEvent", {alive, formatW(kShortArgumentSize, kShortArgumentLength, "%d", state)});
    alphaOne(*gauge);
    batteryTimer_ = kGaugeTime;
}

void PlayableActor::ammoUpdate() {
    // 0x100E20C0: with a weapon in use (+0xDE0) and the HUD's gauges allowed (0x10288C10), the
    // ammunition gauge: its clip's ratio (0x100533B0 over +0x4B0); low (at most
    // m_ammoIndicator_lowPercentage) newly, or reloading (its machine in state 0xE, 0x10013B30):
    // displayAmmoEvent("1"), up for 8 s, alpha 1; while up, setAmmoEvent(1 − ratio, clip,
    // capacity) when the ratio changed. (The bat's clip and capacity are −1: ratio 1, never low)
    const GameManager* gameManager = GameManager::instance();
    if (!weaponInUse_ || !gameManager || !gameManager->hudGaugesShown()) return;

    Hud* hud = currentHud();
    HudElement* ammo = hud ? hud->element(Hud::kAmmoIndicator) : nullptr;
    if (!ammo) return;

    const i32 clip = weaponInUse_->ammunition();
    const i32 capacity = weaponInUse_->clipCapacityNow();
    const f32 ratio = f32(clip) / f32(capacity);
    const bool low = m_ammoIndicator_lowPercentage >= ratio;
    const bool reloading = weaponInUse_->machine().active(kWeaponStateReloading);

    if ((low && !ammoLow_) || reloading) {
        sendHudEvent("displayAmmoEvent", {formatW(kShortArgumentSize, kShortArgumentLength, "1")});
        ammoTimer_ = kGaugeTime;
        alphaOne(*ammo);
    }

    ammoLow_ = low;
    if (0.0f < ammoTimer_ && ratio != ammoRatio_) {
        ammoRatio_ = ratio;
        sendHudEvent("setAmmoEvent", {formatW(kLongArgumentSize, kLongArgumentLength, "%f", f64(1.0f - ratio)),
                                      formatW(kLongArgumentSize, kLongArgumentLength, "%d", clip),
                                      formatW(kLongArgumentSize, kLongArgumentLength, "%d", capacity)});
    }
}

#ifdef ZD_VR
void PlayableActor::handAmmo(bool held) {
    if (held && !handGun_) ammoDisplay();
    if (held && 0.0f < ammoTimer_) ammoTimer_ = kGaugeTime;
    handGun_ = held;
}
#endif

void PlayableActor::ammoDisplay() {
    // 0x100E2860: with the HUD's gauges allowed and the gauge, displayAmmoEvent(shown, icon): shown
    // for a fire-arm (types 1-22 but the melee 6, 0x15, 0x16) that has a clip (0x10053A70: its
    // capacity +0x4B0 isn't −1) while the game player's actor lives; the icon by the type
    // (0x100DF290: 3 for 1 / 0xD / 0xE, 4 for 2 / 0xF / 0x10, 1 for 3 / 0x11 / 0x12, 2 for 4, 5 for
    // 0xB / 0xC, 0 for 0x13 / 0x14, else 6), 0 without a weapon. Not shown: the timer cleared.
    // Shown: alpha 1, up for 8 s, the low state, the ratio and setAmmoEvent
    const GameManager* gameManager = GameManager::instance();
    if (!gameManager || !gameManager->hudGaugesShown()) return;

    Hud* hud = currentHud();
    HudElement* ammo = hud ? hud->element(Hud::kAmmoIndicator) : nullptr;
    if (!ammo) return;

    bool shown = false;
    i32 icon = 0;

    if (weaponInUse_) {
        const i32 type = weaponInUse_->weaponType();
        const bool fireArm = u32(type - 1) < kHandheldTypeCount && type != kWeaponTypeBat &&
                             type != kWeaponTypeMelee15 && type != kWeaponTypeMelee16;

        shown = fireArm && !weaponInUse_->clipEndless() && gamePlayerAlive();
        icon = ammoIconOf(type);
    }

    sendHudEvent("displayAmmoEvent", {formatW(kShortArgumentSize, kShortArgumentLength, shown ? "1" : "0"),
                                      formatW(kShortArgumentSize, kShortArgumentLength, "%d", icon)});
    if (!shown) {
        ammoTimer_ = 0.0f;
        return;
    }

    alphaOne(*ammo);
    ammoTimer_ = kGaugeTime;
    const i32 clip = weaponInUse_->ammunition();
    const i32 capacity = weaponInUse_->clipCapacityNow();
    const f32 ratio = f32(clip) / f32(capacity);

    ammoLow_ = m_ammoIndicator_lowPercentage >= ratio;
    ammoRatio_ = ratio;
    sendHudEvent("setAmmoEvent", {formatW(kLongArgumentSize, kLongArgumentLength, "%f", f64(1.0f - ratio)),
                                  formatW(kLongArgumentSize, kLongArgumentLength, "%d", clip),
                                  formatW(kLongArgumentSize, kLongArgumentLength, "%d", capacity)});
}

void PlayableActor::hudDeath() {
    // 0x100DD790's HUD part, the game flags' bit 6 clear: the current crosshair hidden, the loot log
    // emptied (0x1012E070), the hit indicators' counts (+0xD6C, +0xD5C: [I] not mirrored, none) and
    // the hit screen's time cleared, the hit screen hidden (0x1012FCD0(0)); +0xCAC = 1, +0xCA8 =
    // 1.0: the dead update's one-second timer (deadUpdate, 0x100DDCC0) for the score manager's
    // remark (0x102A8290). The player manager's HUD flags (+0x11E8) lose 2 and
    // gain 4, which the controller's next update turns into the d-pad inventory's reset (0x100EBD30)
    deathDialogPending_ = true;
    deathDialogTimer_ = 1.0f;
    if (manager_) manager_->hudFlagsSet((manager_->hudFlags() & ~2u) | 4u);

    Hud* hud = currentHud();
    if (!hud) return;

    if (Crosshair* crosshair = hud->crosshair()) crosshair->visibleSet(false);  // vt+0x14(0)
    hud->lootLogClear();
    hitScreenTimer_ = 0.0f;
    hud->hitScreenVisibleSet(false);
}

}  // namespace Rabbids
