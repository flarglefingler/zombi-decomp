#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Player/Inventory.h"

// PlayableActorInventory (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorInventory.cpp          (no class of its own)
//   PlayableActorInventory.cpp       (no class of its own)

namespace Rabbids {

// rabbids::PlayableActor's reload: the weapon's blocking flags (+0xDE8) and the RELOAD prompt they
// refresh, the reload's start, end and cancel the reload behaviour (0x22) calls, the automatic
// request after a dry shot, and the tools' stand-in for the inventory's reserve. docs/gameplay/
// firearms.md 6, 9.2; what isn't mirrored: docs/deviations.md T48 (6).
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
    Hud* hud = gameHud();

    if (!hud) return;
    const PlayerManager* pm = PlayerManager::instance();
    const i32 icon = Hud::icon(manager_ ? manager_->inputType() : 0, 0x14, 0);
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
    HumanPuppet* p = puppet();
    if (!w || !p) return;
    const u32 level = player_ ? player_->weaponLevel(u32(w->handlingCategory())) : 0;
    const i32 current = p->actions().action();
    const bool special = w->weaponType() == 0xF;
    i32 a = special ? (current == kAimToNeutre ? kReloadShotgunFromAim : kReloadShotgun)
                    : (current == kAimToNeutre ? kReloadFromAim : kReload);

    if (expertReload(i32(level))) {
        switch (a) {
            case kReload:
                a = kReloadExpert;
                break;
            case kReloadFromAim:
                a = kReloadFromAimExpert;
                break;
            case kReloadShotgun:
                a = kReloadShotgunExpert;
                break;
            case kReloadShotgunFromAim:
                a = kReloadShotgunFromAimExpert;
                break;
            default:
                break;
        }
    }

    p->playAction(a, true, false, 0);
    const GameManager* gm = GameManager::instance();
    const WeaponModifiers* m = gm ? gm->weaponModifiers(u32(w->handlingCategory()), i32(level)) : nullptr;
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
    HumanPuppet* p = puppet();
    if (!w || !p || reason != 0) return;
    (void)action;
    const u32 level = player_ ? player_->weaponLevel(u32(w->handlingCategory())) : 0;
    const GameManager* gm = GameManager::instance();
    const WeaponModifiers* m = gm ? gm->weaponModifiers(u32(w->handlingCategory()), i32(level)) : nullptr;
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
    const HumanPuppet* p = puppet();
    const i32 a = p ? p->actions().action() : -1;

    switch (a) {
        case kReload:
        case kReloadFromAim:
        case kReloadExpert:
        case kReloadFromAimExpert:
            if (w->reloadOneByOne()) return false;
            if (p->actions().notPlaying(a)) return true;
            return aimWanted() && 0.9f < p->actions().nodeRatio(a);  // 0x1025BDC0
        case 0x23:
        case 0x48:
        case 0x49:
        case 0x4A:
        case 0x4C:
        case 0x4D:
        case 0x4E:
        case 0x53:
        case 0x55:
        case 0x56:
        case 0x57:
        case 0x59:
        case 0x5A:
        case 0x5B:
            return false;
        case 0x24:
        case 0x4B:
        case 0x4F:
        case 0x54:
        case 0x58:
        case 0x5C:
            return aimWanted() || p->actions().notPlaying(a);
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
    if (HumanPuppet* p = puppet())
        p->playAction(expertReload(i32(level)) ? kReloadCancelExpert : kReloadCancel, true, false, 0);
    if (weaponInUse_) weaponInUse_->readyAgain();
}

bool PlayableActor::reloadAllowed() const {
    // vt+0x1F0 (0x100E5CB0): not while 40 / 41 (the shot, the dry click) play; then 0x10255ED0: no
    // weapon in hand, or the weapon ready (its vt+0x130: state 9)
    const HumanPuppet* p = puppet();
    const i32 a = p ? p->actions().action() : -1;
    if ((a == kShoot || a == kShootBlank) && !p->actions().notPlaying(a)) return false;
    const Weapon_Entity* w = weaponInHand();

    return !w || w->ready();
}

bool PlayableActor::expertReload(i32 level) const {
    // vt+0x210 (0x100E5C90)
    return m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims <= level;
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
        if (reloadRequestTimer_ <= m_Delay_AutoReload) {
            reloadRequestTimer_ = reloadRequestTimer_ + dt;
            return;
        }

        emptyClip_ = false;
        reloadRequested_ = true;
    }

    reloadRequestTimer_ = 0.0f;
}

// rabbids::PlayableActor's inventory (docs/gameplay/inventory.md 3, 4): its creation and the save's
// state at the spawn (0x100E2BD0), the selection (0x100E6BE0) and the wheel's (0x100E6B20,
// 0x100E6B80), behaviour 0x26's weapon (0x100E5740), the switch's end (0x100E6AC0).
namespace {
constexpr i32 kTakeIn = 0x31, kTakeInFromAim = 0x36, kTakeOut = 0x1E;
}

void PlayableActor::inventoryCreate() {
    // 0x100E2BD0's start: m_BackPack_Inventory_Template (+0x914), a copy for a copied actor
    // (OBJ_Duplicate), +0xDAC; its rabbids::Inventory (0x100D8D80) +0xDB0; then its game player
    // (0x1024A5F0 with +0x328). Without a template, none
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model =
        m_BackPack_Inventory_Template ? g_ai_EngineInterface->objectGet(m_BackPack_Inventory_Template) : nullptr;
    if (!model) {
        inventory_ = nullptr;
        return;
    }

    inventoryObject_ = ai.OBJ_IsDuplicated(object) != 0 ? ai.OBJ_Duplicate(model) : model;
    inventory_ = instanceOf<Inventory>(inventoryObject_);
    if (inventory_) inventory_->playerSet(player_);
}

void PlayableActor::inventoryLoad(const InventoryLayout& layout) {
    // 0x101BE380's inventory part: with an Inventory, 0x1024A7A0(the state's layout, its current item)
    if (inventory_) inventory_->load(layout);
}

void PlayableActor::inventorySpawned() {
    // 0x100E2BD0's end, after the placement: the campaign's Browning (type 1; 2 in the versus modes)
    // in the inventory (0x1024A360): behaviour 0x26 (0x100D85B0) with (1, 0) (0x10105F60) started
    // resumably (0x10253DA0)
    if (!inventory_ || inventory_->indexOf(1) < 0) return;
    BehaviourHandle h;
    startResumable(h, std::make_unique<BehaviourWeaponCurrent>(1, 0));
}

void PlayableActor::selectWeapon(i32 type, bool forward) {
    // 0x100E6BE0
    const i32 i = inventory_ ? inventory_->indexOf(type) : -1;  // 0x1024A360
    Weapon_Entity* w = i >= 0 ? inventory_->weaponOf(i) : nullptr;
    const i32 t = w ? type : -1;

    if (inventory_) inventory_->currentSet(t, forward);  // 0x1024A800
    if (w) {
        // The clip from the current type's slot (0x1024A570), unless the unlimited ammunition (off in
        // retail) or an endless clip
        const i32 n = inventory_->currentCount();
        if (w->clipCapacity() != -1) w->clipSet(n);
        if (u32(t - 1) < 0x16) {
            weaponPickedIndex_ = i;  // +0xDD0
            weaponPicked_ = w;  // +0xDCC

            // With a game player (+0x328), the weapon's six perks as its bits say (0x1019A240 →
            // 0x10054460: each one the weapon can have set or cleared, the pass each time)
            if (player_)
                for (u32 perk = 0; perk < 6; perk++) w->perkSet(perk, player_->perkIs(t, perk));
        }
    }

    weaponIndex_ = i;  // +0xDDC
    weaponSelected_ = w;  // +0xDD8
    switchWeapon();  // 0x100E6890
}

void PlayableActor::weaponRemove(i32 index) {
    // 0x100E66C0
    if (weaponIndex_ == index && weaponIndex_ >= 0) selectWeapon(-1, true);
}

void PlayableActor::selectNextMelee() {
    // 0x100E6B20
    if (!inventory_) return;
    if (weaponIndex_ == -1) {
        weaponIndex_ = inventory_->firstWeapon();  // 0x1024A320
        if (weaponIndex_ == -1) return;
    }

    const i32 i = inventory_->nextMelee();  // 0x1024A3E0
    if (i != -1) selectWeapon(inventory_->itemType(i), true);
}

void PlayableActor::selectPreviousGun() {
    // 0x100E6B80
    if (!inventory_) return;
    if (weaponIndex_ == -1) {
        weaponIndex_ = inventory_->firstWeapon();
        if (weaponIndex_ == -1) return;
    }

    const i32 i = inventory_->previousGun();  // 0x1024A4C0
    if (i != -1) selectWeapon(inventory_->itemType(i), false);
}

void PlayableActor::weaponPrepare(i32 type, bool select, bool sound) {
    // 0x100E5740
    bool held = false;
    if (weaponIndex_ != -1 && weaponSelected_ && inventory_ && inventory_->itemType(weaponIndex_) == type) {
        // 0x10051050 on the weapon selected: its HUD state unless an infinite reserve
        if (weaponSelected_->reserveCapacity() != -1) weaponSelected_->hudStateUpdate();
        switch (type) {
            case 1:
            case 2:
            case 3:
            case 10:
            case 0xB:
            case 0xC:
            case 0xD:
            case 0xE:
            case 0xF:
            case 0x10:
            case 0x11:
            case 0x12:
            case 0x13:
            case 0x14:
            case 0x54:
                held = true;
                break;
            default:
                return;  // (the others: neither the sound nor the selection)
        }
    }

    if (sound) {
        SoundInstanceList l{{0}, 0};
        playSound(0x14, l, -1, -1, 0);  // vt+0x98
    }

    if (select && !held) selectWeapon(type, true);
}

bool PlayableActor::switchOver() const {
    // 0x100E6AC0: not lowering (49, 54); the take-out (30) neither pending nor playing
    const HumanPuppet* p = puppet();
    const i32 a = p ? p->actions().action() : -1;
    if (a == kTakeIn || a == kTakeInFromAim) return false;
    if (a != kTakeOut) return true;

    return !p->actions().pending(kTakeOut) && p->actions().notPlaying(kTakeOut);
}

bool PlayableActor::weaponGive(u32 entityKey, i32 clip, i32 reserve) {
    // Tools only, not the game's (docs/deviations.md 7): the weapon's type (its entity's
    // m_WeaponType) put in the first free slot with `clip` rounds (-1: full) and its ammunition's
    // `reserve` in stacks of its pickup's size after it, each loaded as a save's layout loads a slot
    // (the clamps, the type's instance, 0x101F9610), then the selection (0x100E6BE0) and its switch
    // at once
    OBJ* model = g_ai_EngineInterface->objectGet(entityKey);
    if (!model || !inventory_ || !inventory_->application()) return false;
    i32 type = -1;

    for (i64 i = 0; type == -1; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) break;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);
        if (!c) continue;
        const std::string_view name(c);
        if (name != Weapon_Entity::kClassName && name != "rabbids::Weapon_Entity_HandToHand" &&
            name != "rabbids::Weapon_Entity_Disposable")
            continue;
        g_ai_EngineInterface->modelValuesRead(
            m,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected r(*instance, defaults);
                *static_cast<i32*>(context) = r.view().i32Field("m_WeaponType").value_or(-1);
            },
            &type);
        if (type == -1) break;
    }

    if (type == -1) return false;
    AppInventory& app = *inventory_->application();
    if (!app.slotPut(type, clip)) return false;
    const i32 ammo = Weapon_Entity::ammunitionOf(type);
    if (0 < reserve && u32(ammo - 0x65) < 10) {
        i32 max = 0;
        inventory_->pickableCapacity(ammo, nullptr, &max);
        if (max < 1) max = reserve;
        for (i32 left = reserve; 0 < left; left -= max) app.slotPut(ammo, left < max ? left : max);
    }

    selectWeapon(type, true);
    return true;
}

}  // namespace Rabbids
