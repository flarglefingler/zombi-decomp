#include <bit>

#include "Rabbids/UserInterface/GamePad/APPWeaponLevel.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudCrosshair.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayableActorHud (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorHud.cpp             (no class of its own)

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

void event(const char* name, std::initializer_list<std::string> args) {
    // The interface's vt+0xC (0x6E5540) to player 4
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[4] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->eventCall(kHudPlayer, name, n, argv);
}

// The element's alpha set to 1 when it isn't (the inline form of 0x100E2420 the callers repeat)
void alphaOne(HudElement& e) {
    if (g_AIFunctionTable->MTH_FloatNullEpsilon(e.alpha() - 1.0f) != 0) return;
    e.flagsSet(e.flags() | 0x80);
    e.alphaSet(1.0f);
}

Hud* hud() {
    // DAT_1038D7B4 +0x44 -> +0x508 (the DLL reads through a null HUD; here nothing happens)
    return gameHud();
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
    Hud* h = hud();
    if (!h) return;
    h->hitScreenVisibleSet(0.0f < hitScreenTimer_);
    f32 a = hitScreenTimer_ * std::bit_cast<f32>(0x3F2AAAABu);  // 0.6666667
    if (!(a >= 0.0f)) a = 0.0f;
    if (!(1.0f - a >= 0.0f)) a = 1.0f;
    h->hitScreenAlphaSet(a);
}

void PlayableActor::hudUpdate(f32 dt) {
    // 0x100E4220. First, outside the versus modes (the game flags' bit 6, [I] 0: T18) and with the
    // DRC manager, the weapon level application's notice (0x102AABF0(0x17) -> 0x10210140): without
    // a weapon in use or its handling category (+0xDE0, +0x5A4 −1), (0, 1, the level kept, 0, 0);
    // else the category's level (0x1019ABE0): above the kept one (+0xE0C) kind 2 with a second's
    // delay, else kind 1 when the kills to the next (0x1019AC20) are at most the application's
    // step_Almost, else 0; (1, the category, the level, the kind, the delay); the level kept
    if (DRCManager* drc = DRCManager::instance())
        if (auto* levels = dynamic_cast<APPWeaponLevel*>(drc->applicationAt(0x17))) {
            const Weapon_Entity* weapon = weaponInUse_;
            const i32 category = weapon ? weapon->handlingCategory() : -1;
            if (category == -1) {
                levels->levelNotice(0, 1, weaponState_, 0, 0.0f);
            } else {
                const Player* gp = player_;  // (+0x328)
                const i32 level = gp ? i32(gp->weaponLevel(u32(category))) : 0;
                i32 kind = u32(weaponState_) < u32(level) ? 2 : 0;

                if (kind == 0 && gp && gp->weaponProgress(u32(category)) <= i32(levels->stepAlmost())) kind = 1;
                levels->levelNotice(1, category, level, kind, kind == 2 ? 1.0f : 0.0f);
                weaponState_ = gp ? i32(gp->weaponLevel(u32(category))) : 0;
            }
        }
    const GameManager* gm = GameManager::instance();
    if (!gm || !gm->hudGaugesShown()) return;  // 0x10288C10
    const bool gamePad = kGamePadShows;
    Hud* h = hud();
    if (!h) return;

    // The health bar (+0x4C): from a change of the health (or while the GamePad's application
    // shows, or the health's ratio is at most m_healthbar_lowPercentage, 0.999: hurt at all), shown
    // (hidden when dead, at once) at its frame, trunc(100 − ratio × 99) (frame 1 full, 100 empty),
    // alpha 1, for 8 s; otherwise its time counts down, its alpha follows it over the last second
    // and it hides at 0. +0xDA9 holds it while the GamePad's application shows or the health
    // itself (not its ratio: the DLL compares the health with the percentage) is at most it.
    if (HudElement* bar = h->element(Hud::kHealthBar)) {
        const f32 health = healthOf(false);    // 0x10255200(0)
        const f32 max = maxHealth();           // 0x10255240(0)
        const f32 ratio = health / max;
        bool change = !(health == healthShown_);  // ucomiss: unordered is a change

        if (!change && !healthBarHeld_) {
            if (gamePad || m_healthbar_lowPercentage >= ratio) {
                change = true;
            } else if (0.0f < healthBarTimer_) {
                const f32 t = healthBarTimer_ - dt;
                healthBarTimer_ = t;
                if (!(0.0f < t))
                    bar->visibleSet(false);  // 0x10098A80(0)
                else if (!(1.0f < t))
                    bar->alphaSetIfChanged(t);  // 0x100E2420
            }
        }

        if (change) {
            healthShown_ = health;
            healthBarTimer_ = kGaugeTime;
            const bool alive = gamePlayerAlive();
            bar->visibleSet(alive);

            // 100 − ratio × 99 in floats, truncated (fistp with the rounding control's chop)
            const f32 f = 100.0f - ratio * 99.0f;
            const i32 frame = i32(f);
            if (bar->frame() != frame || (bar->flags() & 4)) {
                bar->frameSet(frame);
                bar->flagsSet((bar->flags() & ~4u) | 8u);
            }

            alphaOne(*bar);
            if (!alive) bar->update(0.0f);  // vt+0x10(0): sent at once
        }

        healthBarHeld_ = gamePad || m_healthbar_lowPercentage >= health;
    }

    // The battery gauge (+0x6C): held up while the battery is at most m_flashLight_BatterieMinToBlink
    // (10), the torch drains while off (+0xECD) or the GamePad's application shows: its display
    // (0x100E2AB0) when it starts, then setBatteryEvent every frame. Otherwise, once it's let go,
    // 8 s more, then setBatteryEvent every frame while time is left (its alpha following the last
    // second), and displayBatteryEvent("0") when it runs out.
    if (HudElement* gauge = h->element(Hud::kBatteryIndicator)) {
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
            const f32 t = batteryTimer_ - dt;
            batteryTimer_ = t;
            if (!(0.0f < t)) {
                event("displayBatteryEvent", {formatW(8, 7, "0")});  // L"0" (0x10318D1C)
                send = false;
            } else if (!(1.0f < t)) {
                gauge->alphaSetIfChanged(t);  // 0x100E2420
            }
        }

        if (send) {
            // 1 − battery × 0.010101 (0x1032AEB4, 1/99 in floats), "%f" into (8, 7)
            const f32 used = 1.0f - battery_ * std::bit_cast<f32>(0x3C257EB5u);
            event("setBatteryEvent", {formatW(8, 7, "%f", f64(used))});
        }
    }

    // The ammunition gauge (+0x70): with the GamePad's application newly up, its display
    // (0x100E2860, +0xE0A set), else the frame's update (0x100E20C0); then, without the GamePad's
    // and not low, its time counts down: its alpha over the last second, displayAmmoEvent("0") at 0
    if (HudElement* ammo = h->element(Hud::kAmmoIndicator)) {
        if (gamePad && !ammoGamePad_) {
            ammoDisplay();
            weaponReEquipped_ = true;
        } else {
            ammoUpdate();
        }

        ammoGamePad_ = gamePad;
        if (!gamePad && !ammoLow_ && 0.0f < ammoTimer_) {
            const f32 t = ammoTimer_ - dt;
            ammoTimer_ = t;
            if (!(0.0f < t)) {
                event("displayAmmoEvent", {formatW(8, 7, "0")});
                return;
            }

            if (!(1.0f < t)) ammo->alphaSetIfChanged(t);
        }
    }
}

void PlayableActor::batteryDisplay() {
    // 0x100E2AB0: with the gauge (+0x6C), displayBatteryEvent(alive, state): 1 off, 2 the low beam,
    // 3 the high beam or the drain while off (+0xECD); its alpha 1; up for 8 s (+0xEA8)
    Hud* h = hud();
    HudElement* gauge = h ? h->element(Hud::kBatteryIndicator) : nullptr;
    if (!gauge) return;
    const std::string alive = formatW(8, 7, gamePlayerAlive() ? "1" : "0");  // L"1" 0x10318CF8 / L"0" 0x10318D1C
    const i32 state = drainWhileOff_ ? 3 : (m_displayFlashLight ? (highBeam_ ? 3 : 2) : 1);
    event("displayBatteryEvent", {alive, formatW(8, 7, "%d", state)});
    alphaOne(*gauge);
    batteryTimer_ = kGaugeTime;
}

void PlayableActor::ammoUpdate() {
    // 0x100E20C0: with a weapon in use (+0xDE0) and the HUD's gauges allowed (0x10288C10), the
    // ammunition gauge: its clip's ratio (0x100533B0 over +0x4B0); low (at most
    // m_ammoIndicator_lowPercentage) newly, or reloading (its machine in state 0xE, 0x10013B30):
    // displayAmmoEvent("1"), up for 8 s, alpha 1; while up, setAmmoEvent(1 − ratio, clip,
    // capacity) when the ratio changed. (The bat's clip and capacity are −1: ratio 1, never low)
    const GameManager* gm = GameManager::instance();
    if (!weaponInUse_ || !gm || !gm->hudGaugesShown()) return;
    Hud* h = hud();
    HudElement* ammo = h ? h->element(Hud::kAmmoIndicator) : nullptr;
    if (!ammo) return;
    const i32 clip = weaponInUse_->ammunition();
    const i32 capacity = weaponInUse_->clipCapacityNow();
    const f32 ratio = f32(clip) / f32(capacity);
    const bool low = m_ammoIndicator_lowPercentage >= ratio;
    const bool reloading = weaponInUse_->machine().active(0xE);

    if ((low && !ammoLow_) || reloading) {
        event("displayAmmoEvent", {formatW(8, 7, "1")});
        ammoTimer_ = kGaugeTime;
        alphaOne(*ammo);
    }

    ammoLow_ = low;
    if (0.0f < ammoTimer_ && ratio != ammoRatio_) {
        ammoRatio_ = ratio;
        event("setAmmoEvent", {formatW(0x10, 0xF, "%f", f64(1.0f - ratio)), formatW(0x10, 0xF, "%d", clip),
                               formatW(0x10, 0xF, "%d", capacity)});
    }
}

void PlayableActor::ammoDisplay() {
    // 0x100E2860: with the HUD's gauges allowed and the gauge, displayAmmoEvent(shown, icon): shown
    // for a fire-arm (types 1-22 but the melee 6, 0x15, 0x16) that has a clip (0x10053A70: its
    // capacity +0x4B0 isn't −1) while the game player's actor lives; the icon by the type
    // (0x100DF290: 3 for 1 / 0xD / 0xE, 4 for 2 / 0xF / 0x10, 1 for 3 / 0x11 / 0x12, 2 for 4, 5 for
    // 0xB / 0xC, 0 for 0x13 / 0x14, else 6), 0 without a weapon. Not shown: the timer cleared.
    // Shown: alpha 1, up for 8 s, the low state, the ratio and setAmmoEvent
    const GameManager* gm = GameManager::instance();
    if (!gm || !gm->hudGaugesShown()) return;
    Hud* h = hud();
    HudElement* ammo = h ? h->element(Hud::kAmmoIndicator) : nullptr;
    if (!ammo) return;
    bool shown = false;
    i32 icon = 0;

    if (weaponInUse_) {
        const i32 t = weaponInUse_->weaponType();
        const bool fireArm = u32(t - 1) < 0x16u && t != 6 && t != 0x15 && t != 0x16;
        shown = fireArm && !weaponInUse_->clipEndless() && gamePlayerAlive();
        switch (t) {
            case 1:
            case 0xD:
            case 0xE:
                icon = 3;
                break;
            case 2:
            case 0xF:
            case 0x10:
                icon = 4;
                break;
            case 3:
            case 0x11:
            case 0x12:
                icon = 1;
                break;
            case 4:
                icon = 2;
                break;
            case 0xB:
            case 0xC:
                icon = 5;
                break;
            case 0x13:
            case 0x14:
                icon = 0;
                break;
            default:
                icon = 6;
                break;
        }
    }

    event("displayAmmoEvent", {formatW(8, 7, shown ? "1" : "0"), formatW(8, 7, "%d", icon)});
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
    event("setAmmoEvent", {formatW(0x10, 0xF, "%f", f64(1.0f - ratio)), formatW(0x10, 0xF, "%d", clip),
                           formatW(0x10, 0xF, "%d", capacity)});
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
    Hud* h = hud();
    if (!h) return;
    if (Crosshair* c = h->crosshair()) c->visibleSet(false);  // vt+0x14(0)
    h->lootLogClear();
    hitScreenTimer_ = 0.0f;
    h->hitScreenVisibleSet(false);
}

}  // namespace Rabbids
