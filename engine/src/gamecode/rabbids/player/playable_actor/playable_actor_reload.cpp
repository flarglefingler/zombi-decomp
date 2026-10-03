// rabbids::PlayableActor's reload: the weapon's blocking flags (+0xDE8) and the RELOAD prompt they
// refresh, the reload's start, end and cancel the reload behaviour (0x22) calls, the automatic
// request after a dry shot, and the tools' stand-in for the inventory's reserve. docs/gameplay/
// firearms.md 6, 9.2; what isn't mirrored: docs/deviations.md T48 (6).
#include "rabbids/managers/game_manager.h"
#include "rabbids/hud/hud.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i32 kReload = 0x22, kReloadFromAim = 0x40, kReloadExpert = 0x51, kReloadFromAimExpert = 0x52;
constexpr i32 kAimToNeutre = 0x30, kShoot = 0x28, kShootBlank = 0x29;
constexpr i32 kReloadCancel = 0x24, kReloadCancelExpert = 0x54;
constexpr i32 kReloadRound = 0x23, kReloadRoundExpert = 0x53;
constexpr i32 kReloadShotgun = 0x48, kReloadShotgunFromAim = 0x4C, kReloadShotgunExpert = 0x55,
              kReloadShotgunFromAimExpert = 0x59;

void reloadRoundCallback(void* context, i32 action, i32 reason) {
    // 0x100E5F50 as an arms action's end callback
    static_cast<PlayableActor*>(context)->reloadRoundEnded(action, reason);
}
}  // namespace

void PlayableActor::weaponFlagsSet(u32 bits) {
    // 0x100594B0: the bits set; the prompt refreshed when the weapon was usable (vt+0x1E4) and isn't
    const bool was = weaponUsable();
    weaponDisabled_ |= bits;
    if (was && weaponDisabled_ != 0) reloadPromptUpdate();
}

void PlayableActor::weaponFlagsClear(u32 bits) {
    // 0x100594F0: the bits cleared; the prompt refreshed when some were set and none are now
    const u32 before = weaponDisabled_;
    weaponDisabled_ = ~bits & before;
    if (before != 0 && weaponUsable()) reloadPromptUpdate();
}

void PlayableActor::reloadPromptUpdate() {
    // 0x100E6330: with a game player (+0x328), RELOAD shown when the weapon is usable (vt+0x1E4),
    // the front kick isn't out (+0xE20) and the weapon in hand's warning holds (0x10054210); (the
    // versus mode's part: [I] off); its icon the HUD's for action 20 on the player's device type
    // (0x1012F200), its text the player manager's m_LocalizationMenuBank's rank 7, entry 0x11
    // ("RELOAD"); into the HUD's active text (0x1012E530)
    if (!player_) return;
    const Weapon_Entity* w = weaponInHand();
    const bool show = weaponUsable() && !kickOut_ && w && w->reloadWarning();
    zd_Hud* hud = zd_GameHud();
    if (!hud) return;
    const PlayerManager* pm = PlayerManager::instance();
    const i32 icon = zd_Hud::icon(manager_ ? manager_->inputType() : 0, 0x14, 0);
    StringStruct text;
    text.owner = pm ? pm->localizationMenuBank() : 0;
    text.txtRank = 7;
    text.txdRank = 0x11;
    hud->activeTextSet(show, text.text(), icon);
}

void PlayableActor::reloadStart(f32 length, f32 speed) {
    // vt+0x1DC (0x100E64C0): +0xDEC cleared; with a weapon in hand, its arms' action: 34 Reload, 64
    // from the aim's end (48), 81 / 82 the expert ones (vt+0x210 at its handling level); for type
    // 0xF (the double-barrelled shotgun) 72 / 76, 85 / 89; played (0x1025BF60), at its handling
    // modifiers' Reload ratio when it has them, the length the action's over it; one by one
    // (m_Reload_OneByOne) but for type 0xF, the end callback 0x100E5F50 on it, which goes on with
    // the rounds, and nothing more; else the length `length` when it isn't 0, then the weapon's
    // reload (the Actor's 0x10255F50)
    reloadAimLock_ = false;  // +0xDEC
    Weapon_Entity* w = weaponInHand();
    HumanPuppetFPS* p = puppet();
    if (!w || !p) return;
    const u32 level = player_ ? player_->weaponLevel(u32(w->handlingCategory())) : 0;
    const i32 current = p->actions().action();
    const bool special = w->weaponType() == 0xF;
    i32 a = special ? (current == kAimToNeutre ? kReloadShotgunFromAim : kReloadShotgun)
                    : (current == kAimToNeutre ? kReloadFromAim : kReload);
    if (expertReload(i32(level))) {
        switch (a) {
            case kReload: a = kReloadExpert; break;
            case kReloadFromAim: a = kReloadFromAimExpert; break;
            case kReloadShotgun: a = kReloadShotgunExpert; break;
            case kReloadShotgunFromAim: a = kReloadShotgunFromAimExpert; break;
            default: break;
        }
    }
    p->playAction(a, true, false, 0);
    const GameManager* gm = GameManager::instance();
    const zd_WeaponModifiers* m = gm ? gm->weaponModifiers(u32(w->handlingCategory()), i32(level)) : nullptr;
    f32 d = p->actionDuration(a);  // 0x1025BD90
    if (m) {
        p->actions().speedSet(a, m->reload);  // 0x1025BF00
        speed = m->reload;
        d = d / speed;
    }
    if (w->reloadOneByOne() && !special) {
        p->actions().endCallbackSet(this, &reloadRoundCallback);  // 0x1025BC10
        return;
    }
    if (length != 0.0f) d = length;
    weaponReloadStart(d, speed);
}

void PlayableActor::reloadRoundEnded(i32 action, i32 reason) {
    // 0x100E5F50, when the action ended by itself (reason 0): r the handling modifiers' Reload ratio
    // (1 without); the weapon not in its reload (0xE) yet: its reload (0x100DD410) with 35's length
    // over r; then, with the clip not full and a reserve (and not after a 35 with the unlimited
    // ammunition: [I] off): 35 (83 expert) at r with this callback again, and the weapon's round
    // (0x10055FB0) of that length over r; else 36 (84 expert) at r and, for type 2 (the pump
    // shotgun), the weapon's round with the end (its puppet's 4 ReloadEnd). (+0xDEC, which would
    // cancel instead, vt+0x1E0, is never set: only cleared.)
    Weapon_Entity* w = weaponInHand();
    HumanPuppetFPS* p = puppet();
    if (!w || !p || reason != 0) return;
    (void)action;
    const u32 level = player_ ? player_->weaponLevel(u32(w->handlingCategory())) : 0;
    const GameManager* gm = GameManager::instance();
    const zd_WeaponModifiers* m = gm ? gm->weaponModifiers(u32(w->handlingCategory()), i32(level)) : nullptr;
    const f32 r = m ? m->reload : 1.0f;
    if (!w->machine().currentIs(0xE)) w->reloadStart(p->actionDuration(kReloadRound) / r, r);  // 0x10013B30, 0x100DD410
    const bool expert = expertReload(i32(level));
    if (!w->clipFull() && w->reserve() != 0) {  // 0x100541A0, 0x100533F0
        if (reloadAimLock_) {
            reloadCancel();
            return;
        }
        const i32 b = expert ? kReloadRoundExpert : kReloadRound;
        p->playAction(b, true, false, 0);
        p->actions().speedSet(b, r);
        p->actions().endCallbackSet(this, &reloadRoundCallback);
        w->reloadRound(p->actionDuration(b) / r, r, false);
    } else {
        if (reloadAimLock_) {
            reloadCancel();
            return;
        }
        const i32 b = expert ? kReloadCancelExpert : kReloadCancel;
        p->playAction(b, true, false, 0);
        p->actions().speedSet(b, r);
        if (w->weaponType() != 2) return;
        w->reloadRound(p->actionDuration(b) / r, r, true);
    }
}

void PlayableActor::weaponReloadStart(f32 length, f32 speed) {
    // The Actor's 0x10255F50: the weapon in hand, with a clip that isn't endless, gets the reload's
    // length (when positive) and speed in its current attack (+0x570: m_Reloading_Duration,
    // m_Reloading_AnimationSpeed) and the event 0xE (its reload): the weapon's 0x100DD410 inline
    if (Weapon_Entity* w = weaponInHand()) w->reloadStart(length, speed);
}

bool PlayableActor::reloadDone() const {
    // vt+0x1EC (0x100E5CF0): done without a weapon in hand; with 34 / 64 / 81 / 82 playing, once it
    // has played, or with the aim wanted past 0.9 of it (not for a one-by-one reload); the
    // one-by-one reload's actions (0x23, 0x48..0x5B) not done; any other action done
    const Weapon_Entity* w = weaponInHand();
    if (!w) return true;
    const HumanPuppetFPS* p = puppet();
    const i32 a = p ? p->actions().action() : -1;
    switch (a) {
        case kReload: case kReloadFromAim: case kReloadExpert: case kReloadFromAimExpert:
            if (w->reloadOneByOne()) return false;
            if (p->actions().zd_NotPlaying(a)) return true;
            return aimWanted() && 0.9f < p->actions().nodeRatio(a);  // 0x1025BDC0
        case 0x23: case 0x48: case 0x49: case 0x4A: case 0x4C: case 0x4D: case 0x4E: case 0x53:
        case 0x55: case 0x56: case 0x57: case 0x59: case 0x5A: case 0x5B:
            return false;
        case 0x24: case 0x4B: case 0x4F: case 0x54: case 0x58: case 0x5C:
            return aimWanted() || p->actions().zd_NotPlaying(a);
        default:
            return true;
    }
}

void PlayableActor::reloadCancel() {
    // vt+0x1E0 (0x100E5990): 0x10255E90 (not done: the weapon in hand in its reload, 0xE, back to
    // ready, its vt+0x160); with a weapon in hand its 36 ReloadCancel, 84 the expert's (both empty
    // in the pistol's kit) played; the weapon in use's vt+0x160 (event 9)
    if (!reloadDone())
        if (Weapon_Entity* w = weaponInHand(); w && w->machine().currentIs(0xE)) w->readyAgain();
    Weapon_Entity* w = weaponInHand();
    if (!w) return;
    const u32 level = player_ ? player_->weaponLevel(u32(w->handlingCategory())) : 0;
    if (HumanPuppetFPS* p = puppet()) p->playAction(expertReload(i32(level)) ? kReloadCancelExpert : kReloadCancel, true, false, 0);
    if (weaponInUse_) weaponInUse_->readyAgain();
}

bool PlayableActor::reloadAllowed() const {
    // vt+0x1F0 (0x100E5CB0): not while 40 / 41 (the shot, the dry click) play; then 0x10255ED0: no
    // weapon in hand, or the weapon ready (its vt+0x130: state 9)
    const HumanPuppetFPS* p = puppet();
    const i32 a = p ? p->actions().action() : -1;
    if ((a == kShoot || a == kShootBlank) && !p->actions().zd_NotPlaying(a)) return false;
    const Weapon_Entity* w = weaponInHand();
    return !w || w->ready();
}

bool PlayableActor::expertReload(i32 level) const {
    // vt+0x210 (0x100E5C90)
    return expertReloadLevel_ <= level;
}

void PlayableActor::reloadRequestUpdate(f32 dt) {
    // 0x100E6DF0's reload part, with a weapon in use: +0xDE4 its m_Reload_BlankShotBeforeForced
    // while its clip isn't empty; (+0xDEE, the switch after an empty clip: never set); after a dry
    // shot (+0xDEF, set by the shot 0x100E6760) the timer +0xDF0 runs to m_Delay_AutoReload, then
    // +0xDEF cleared and the automatic request (+0xDF4) set; the timer 0 otherwise
    if (!weaponInUse_) return;
    const i32 blank = weaponInUse_->reloadBlankShotBeforeForced() ? 1 : 0;
    if (blankShotBeforeForced_ != blank && !weaponInUse_->clipEmpty()) blankShotBeforeForced_ = blank;
    if (emptyClip_) {
        if (reloadRequestTimer_ <= delayAutoReload_) {
            reloadRequestTimer_ = reloadRequestTimer_ + dt;
            return;
        }
        emptyClip_ = false;
        reloadRequested_ = true;
    }
    reloadRequestTimer_ = 0.0f;
}

i32 PlayableActor::zd_Reserve(i32 weaponType) const {
    auto it = zd_reserve_.find(weaponType);
    return it == zd_reserve_.end() ? 0 : it->second;
}

void PlayableActor::zd_ReserveTake(i32 weaponType, i32 n) {
    // (0x1024A630's part, the rounds leaving the inventory: the stand-in's count)
    auto it = zd_reserve_.find(weaponType);
    if (it != zd_reserve_.end()) it->second = it->second - n < 0 ? 0 : it->second - n;
}

}  // namespace rabbids
