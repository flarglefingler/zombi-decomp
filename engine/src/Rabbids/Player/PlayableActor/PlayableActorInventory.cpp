#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Player/Inventory.h"

// PlayableActorInventory (source): the survivor's reload and its inventory, as members of rabbids::PlayableActor.
// The file has no class of its own, so no slot id. It holds two parts:
//   - the reload: the weapon's blocking flags and the RELOAD prompt they refresh, the reload's start, end and cancel
//     the reload behaviour (0x22) calls, and the automatic request after a dry shot
//     (docs/gameplay/firearms.md 6, 9.2);
//   - the inventory: its creation, the selection and the wheel's, behaviour 0x26's weapon and the switch's end
//     (docs/gameplay/inventory.md 3, 4).
// Each part keeps its own comments, addresses and markers.
// Was: playable_actor_reload.cpp, playable_actor_inventory.cpp

namespace Rabbids {

// rabbids::PlayableActor's reload: the weapon's blocking flags (+0xDE8) and the RELOAD prompt they
// refresh, the reload's start, end and cancel the reload behaviour (0x22) calls, the automatic
// request after a dry shot, and the tools' stand-in for the inventory's reserve. docs/gameplay/
// firearms.md 6, 9.2; what isn't mirrored: docs/deviations.md T48 (6).
namespace {

// The arms' actions of the reload (the puppet's action ids)
constexpr i32 kReload = 0x22;               // 34 Reload
constexpr i32 kReloadFromAim = 0x40;        // 64 Reload from the aim's end
constexpr i32 kReloadExpert = 0x51;         // 81 Reload, the expert's
constexpr i32 kReloadFromAimExpert = 0x52;  // 82 Reload from the aim's end, the expert's
constexpr i32 kAimToNeutre = 0x30;          // 48 the aim's end
constexpr i32 kShoot = 0x28;                // 40 the shot
constexpr i32 kShootBlank = 0x29;           // 41 the dry click
constexpr i32 kReloadCancel = 0x24;         // 36 ReloadCancel
constexpr i32 kReloadCancelExpert = 0x54;   // 84 ReloadCancel, the expert's
constexpr i32 kReloadRound = 0x23;          // 35 one round in
constexpr i32 kReloadRoundExpert = 0x53;    // 83 one round in, the expert's

// The double-barrelled shotgun's reload actions (weapon type 0xF), one group of four for each way to begin it, the
// normal and the expert's, from the neutral stance and from the aim's end: the first one starts the reload and the
// last one cancels it (the done test sorts them so). The two between them are [I] not traced one by one: they are only
// told apart as actions of the one-by-one reload.
constexpr i32 kReloadShotgun = 0x48;                     // 72
constexpr i32 kReloadShotgunStage2 = 0x49;               // 73 [I]
constexpr i32 kReloadShotgunStage3 = 0x4A;               // 74 [I]
constexpr i32 kReloadShotgunCancel = 0x4B;               // 75
constexpr i32 kReloadShotgunFromAim = 0x4C;              // 76
constexpr i32 kReloadShotgunFromAimStage2 = 0x4D;        // 77 [I]
constexpr i32 kReloadShotgunFromAimStage3 = 0x4E;        // 78 [I]
constexpr i32 kReloadShotgunFromAimCancel = 0x4F;        // 79
constexpr i32 kReloadShotgunExpert = 0x55;               // 85
constexpr i32 kReloadShotgunExpertStage2 = 0x56;         // 86 [I]
constexpr i32 kReloadShotgunExpertStage3 = 0x57;         // 87 [I]
constexpr i32 kReloadShotgunExpertCancel = 0x58;         // 88
constexpr i32 kReloadShotgunFromAimExpert = 0x59;        // 89
constexpr i32 kReloadShotgunFromAimExpertStage2 = 0x5A;  // 90 [I]
constexpr i32 kReloadShotgunFromAimExpertStage3 = 0x5B;  // 91 [I]
constexpr i32 kReloadShotgunFromAimExpertCancel = 0x5C;  // 92

// The weapon types and states the reload tests
constexpr i32 kWeaponTypePumpShotgun = 2;     // the pump shotgun: its last round goes in with the end
constexpr i32 kWeaponTypeDoubleBarrel = 0xF;  // the double-barrelled shotgun, reloaded in one go
constexpr i32 kWeaponStateReload = 0xE;       // the weapon's machine state (event 0xE): in its reload

// The part of the action's length (as a ratio of it) past which a wanted aim ends the reload
constexpr f32 kReloadAimCutRatio = 0.9f;

// The RELOAD prompt (0x100E6330)
constexpr i32 kReloadPromptHudAction = 0x14;  // 20: the HUD's action whose icon the prompt shows
constexpr i32 kReloadPromptTextRank = 7;      // the player manager's m_LocalizationMenuBank's rank
constexpr i32 kReloadPromptTextEntry = 0x11;  // its entry 17 ("RELOAD")

void reloadRoundCallback(void* context, i32 action, i32 reason) {
    // 0x100E5F50 as an arms action's end callback
    static_cast<PlayableActor*>(context)->reloadRoundEnded(action, reason);
}

}  // namespace

void PlayableActor::weaponFlagsSet(u32 bits) {
    // 0x100594B0: the bits set; the prompt refreshed when the weapon was usable (vt+0x1E4) and isn't
    const bool wasUsable = weaponUsable();
    weaponDisabled_ |= bits;
    if (wasUsable && weaponDisabled_ != 0) reloadPromptUpdate();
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
    if (!player_ || player_->remote) return;

    const Weapon_Entity* weapon = weaponInHand();
    const bool show = weaponUsable() && !kickOut_ && weapon && weapon->reloadWarning();
    Hud* hud = gameHud();

    if (!hud) return;

    const PlayerManager* playerManager = PlayerManager::instance();
    const i32 icon = Hud::icon(manager_ ? manager_->inputType() : 0, kReloadPromptHudAction, 0);
    StringStruct text;

    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kReloadPromptTextRank;
    text.txdRank = kReloadPromptTextEntry;
    hud->activeTextSet(show, text.text(), icon);
}

namespace {
constexpr f32 kRemoteSpeedScale = 1024.0f;  // ours (co-op): a reload's speed in the body's event, in 1024ths
}  // namespace

void PlayableActor::reloadStart(f32 length, f32 speed) {
    // vt+0x1DC (0x100E64C0): +0xDEC cleared; with a weapon in hand, its arms' action: 34 Reload, 64
    // from the aim's end (48), 81 / 82 the expert ones (vt+0x210 at its handling level); for type
    // 0xF (the double-barrelled shotgun) 72 / 76, 85 / 89; played (0x1025BF60), at its handling
    // modifiers' Reload ratio when it has them, the length the action's over it; one by one
    // (m_Reload_OneByOne) but for type 0xF, the end callback 0x100E5F50 on it, which goes on with
    // the rounds, and nothing more; else the length `length` when it isn't 0, then the weapon's
    // reload (the Actor's 0x10255F50)
    reloadAimLock_ = false;  // +0xDEC

    Weapon_Entity* weapon = weaponInHand();
    HumanPuppet* humanPuppet = puppet();
    if (!weapon || !humanPuppet) return;

    const u32 level = player_ ? player_->weaponLevel(u32(weapon->handlingCategory())) : 0;
    const i32 currentAction = humanPuppet->actions().action();
    const bool doubleBarrel = weapon->weaponType() == kWeaponTypeDoubleBarrel;
    i32 action = doubleBarrel ? (currentAction == kAimToNeutre ? kReloadShotgunFromAim : kReloadShotgun)
                              : (currentAction == kAimToNeutre ? kReloadFromAim : kReload);

    if (expertReload(i32(level))) {
        switch (action) {
            case kReload:
                action = kReloadExpert;
                break;
            case kReloadFromAim:
                action = kReloadFromAimExpert;
                break;
            case kReloadShotgun:
                action = kReloadShotgunExpert;
                break;
            case kReloadShotgunFromAim:
                action = kReloadShotgunFromAimExpert;
                break;
            default:
                break;
        }
    }

    humanPuppet->playAction(action, true, false, 0);

    const GameManager* gameManager = GameManager::instance();
    const WeaponModifiers* modifiers =
        gameManager ? gameManager->weaponModifiers(u32(weapon->handlingCategory()), i32(level)) : nullptr;
    f32 duration = humanPuppet->actionDuration(action);  // 0x1025BD90

    if (modifiers) {
        humanPuppet->actions().speedSet(action, modifiers->reload);  // 0x1025BF00
        speed = modifiers->reload;
        duration = duration / speed;
    }

    // Ours (co-op): the other players see the reload on this player's body: from the aim's end (bit 0) and at its speed (the rest, in
    // 1024ths: the reload sounds' pitch follows the sound global the weapon sets from it, coop.md 12.60)
    if (!remoteBody()) {
        const i32 speedCode = i32(speed * kRemoteSpeedScale + 0.5f);
        // Double-barrel reloads also need the exact opening clip and shell count.
        const bool both = doubleBarrel && weapon->ammunition() == 0 && weapon->reserve() != 1;
        const i32 argument = doubleBarrel ? action | (both ? 0x100 : 0) | (speedCode << 9)
                                          : (currentAction == kAimToNeutre ? 1 : 0) | (speedCode << 1);
        CoopLink::bodyEventSend(u8(RemoteBodyEvent::Reload), weapon->weaponType(), argument);
    }

    if (weapon->reloadOneByOne() && !doubleBarrel) {
        humanPuppet->actions().endCallbackSet(this, &reloadRoundCallback);  // 0x1025BC10
        return;
    }

    if (length != 0.0f) duration = length;
    weaponReloadStart(duration, speed);
}

void PlayableActor::reloadRoundEnded(i32 action, i32 reason) {
    // 0x100E5F50, when the action ended by itself (reason 0): r the handling modifiers' Reload ratio
    // (1 without); the weapon not in its reload (0xE) yet: its reload (0x100DD410) with 35's length
    // over r; then, with the clip not full and a reserve (and not after a 35 with the unlimited
    // ammunition: [I] off): 35 (83 expert) at r with this callback again, and the weapon's round
    // (0x10055FB0) of that length over r; else 36 (84 expert) at r and, for type 2 (the pump
    // shotgun), the weapon's round with the end (its puppet's 4 ReloadEnd). (+0xDEC, which would
    // cancel instead, vt+0x1E0, is never set: only cleared.)
    Weapon_Entity* weapon = weaponInHand();
    HumanPuppet* humanPuppet = puppet();
    if (!weapon || !humanPuppet || reason != 0) return;

    (void)action;

    const u32 level = player_ ? player_->weaponLevel(u32(weapon->handlingCategory())) : 0;
    const GameManager* gameManager = GameManager::instance();
    const WeaponModifiers* modifiers =
        gameManager ? gameManager->weaponModifiers(u32(weapon->handlingCategory()), i32(level)) : nullptr;
    const f32 reloadRatio = modifiers ? modifiers->reload : 1.0f;

    if (!weapon->machine().currentIs(kWeaponStateReload)) {
        // 0x10013B30, 0x100DD410
        weapon->reloadStart(humanPuppet->actionDuration(kReloadRound) / reloadRatio, reloadRatio);
    }

    const bool expert = expertReload(i32(level));
    if (!weapon->clipFull() && weapon->reserve() != 0) {  // 0x100541A0, 0x100533F0
        if (reloadAimLock_) {
            reloadCancel();
            return;
        }

        const i32 roundAction = expert ? kReloadRoundExpert : kReloadRound;
        humanPuppet->playAction(roundAction, true, false, 0);
        humanPuppet->actions().speedSet(roundAction, reloadRatio);
        humanPuppet->actions().endCallbackSet(this, &reloadRoundCallback);
        weapon->reloadRound(humanPuppet->actionDuration(roundAction) / reloadRatio, reloadRatio, false);
        // Ours (co-op, coop.md 12.23): the others see each round go in
        if (!remoteBody()) CoopLink::bodyEventSend(u8(RemoteBodyEvent::ReloadRound), weapon->weaponType(), roundAction);
    } else {
        if (reloadAimLock_) {
            reloadCancel();
            return;
        }

        const i32 cancelAction = expert ? kReloadCancelExpert : kReloadCancel;
        humanPuppet->playAction(cancelAction, true, false, 0);
        humanPuppet->actions().speedSet(cancelAction, reloadRatio);
        // Ours (co-op, coop.md 12.23): ... and the reload's end
        if (!remoteBody())
            CoopLink::bodyEventSend(u8(RemoteBodyEvent::ReloadRound), weapon->weaponType(), cancelAction);
        if (weapon->weaponType() != kWeaponTypePumpShotgun) return;

        weapon->reloadRound(humanPuppet->actionDuration(cancelAction) / reloadRatio, reloadRatio, true);
    }
}

void PlayableActor::weaponReloadStart(f32 length, f32 speed) {
    // The Actor's 0x10255F50: the weapon in hand, with a clip that isn't endless, gets the reload's
    // length (when positive) and speed in its current attack (+0x570: m_Reloading_Duration,
    // m_Reloading_AnimationSpeed) and the event 0xE (its reload): the weapon's 0x100DD410 inline
    if (Weapon_Entity* weapon = weaponInHand()) weapon->reloadStart(length, speed);
}

bool PlayableActor::reloadDone() const {
    // vt+0x1EC (0x100E5CF0): done without a weapon in hand; with 34 / 64 / 81 / 82 playing, once it
    // has played, or with the aim wanted past 0.9 of it (not for a one-by-one reload); the
    // one-by-one reload's actions (0x23, 0x48..0x5B) not done; any other action done
    const Weapon_Entity* weapon = weaponInHand();
    if (!weapon) return true;

    const HumanPuppet* humanPuppet = puppet();
    const i32 action = humanPuppet ? humanPuppet->actions().action() : -1;

    switch (action) {
        case kReload:
        case kReloadFromAim:
        case kReloadExpert:
        case kReloadFromAimExpert:
            if (weapon->reloadOneByOne()) return false;
            if (humanPuppet->actions().notPlaying(action)) return true;

            return aimWanted() && kReloadAimCutRatio < humanPuppet->actions().nodeRatio(action);  // 0x1025BDC0
        case kReloadRound:
        case kReloadShotgun:
        case kReloadShotgunStage2:
        case kReloadShotgunStage3:
        case kReloadShotgunFromAim:
        case kReloadShotgunFromAimStage2:
        case kReloadShotgunFromAimStage3:
        case kReloadRoundExpert:
        case kReloadShotgunExpert:
        case kReloadShotgunExpertStage2:
        case kReloadShotgunExpertStage3:
        case kReloadShotgunFromAimExpert:
        case kReloadShotgunFromAimExpertStage2:
        case kReloadShotgunFromAimExpertStage3:
            return false;
        case kReloadCancel:
        case kReloadShotgunCancel:
        case kReloadShotgunFromAimCancel:
        case kReloadCancelExpert:
        case kReloadShotgunExpertCancel:
        case kReloadShotgunFromAimExpertCancel:
            return aimWanted() || humanPuppet->actions().notPlaying(action);
        default:
            return true;
    }
}

void PlayableActor::reloadCancel() {
    // vt+0x1E0 (0x100E5990): 0x10255E90 (not done: the weapon in hand in its reload, 0xE, back to
    // ready, its vt+0x160); with a weapon in hand its 36 ReloadCancel, 84 the expert's (both empty
    // in the pistol's kit) played; the weapon in use's vt+0x160 (event 9)
    if (!reloadDone())
        if (Weapon_Entity* inReload = weaponInHand(); inReload && inReload->machine().currentIs(kWeaponStateReload))
            inReload->readyAgain();

    Weapon_Entity* weapon = weaponInHand();
    if (!weapon) return;

    const u32 level = player_ ? player_->weaponLevel(u32(weapon->handlingCategory())) : 0;
    const i32 cancel = expertReload(i32(level)) ? kReloadCancelExpert : kReloadCancel;
    if (HumanPuppet* humanPuppet = puppet()) humanPuppet->playAction(cancel, true, false, 0);
    if (!remoteBody())  // ours (co-op, coop.md 12.56): its body cancels too on the other machines
        CoopLink::bodyEventSend(u8(RemoteBodyEvent::ReloadCancel), weapon->weaponType(), cancel);

    if (weaponInUse_) weaponInUse_->readyAgain();
}

bool PlayableActor::reloadAllowed() const {
    // vt+0x1F0 (0x100E5CB0): not while 40 / 41 (the shot, the dry click) play; then 0x10255ED0: no
    // weapon in hand, or the weapon ready (its vt+0x130: state 9)
    const HumanPuppet* humanPuppet = puppet();
    const i32 action = humanPuppet ? humanPuppet->actions().action() : -1;
    if ((action == kShoot || action == kShootBlank) && !humanPuppet->actions().notPlaying(action)) return false;

    const Weapon_Entity* weapon = weaponInHand();

    return !weapon || weapon->ready();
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

    const i32 blankShot = weaponInUse_->reloadBlankShotBeforeForced() ? 1 : 0;
    if (blankShotBeforeForced_ != blankShot && !weaponInUse_->clipEmpty()) blankShotBeforeForced_ = blankShot;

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

// The arms' actions of the weapon switch
constexpr i32 kTakeIn = 0x31;         // 49 the lowering
constexpr i32 kTakeInFromAim = 0x36;  // 54 the lowering from the aim
constexpr i32 kTakeOut = 0x1E;        // 30 the take-out

// The weapon types (the entity's m_WeaponType; the inventory's item types)
constexpr i32 kWeaponTypeBrowning = 1;  // the campaign's Browning (2 in the versus modes), 0x100E2BD0's end
constexpr i32 kWeaponTypeCount = 0x16;  // the selected types 1..0x16 are the ones that set picked weapon + perks
constexpr u32 kPerkCount = 6;           // 0x1019A240: the six perks a weapon can have

// The sound the weapon's preparation plays (vt+0x98): [I] the sound of the weapon coming out, not traced
constexpr i32 kWeaponPrepareSound = 0x14;

// The tools' weapon give (docs/deviations.md 7)
constexpr i64 kAiModifierClass = 0x45;      // class 69 "AI": the entity's model modifiers, searched for the weapon's
constexpr i32 kFirstAmmunitionItem = 0x65;  // the inventory's ammunition items, 0x65 .. 0x6E
constexpr u32 kAmmunitionItemCount = 10;

}  // namespace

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
    if (!inventory_ || inventory_->indexOf(kWeaponTypeBrowning) < 0) return;

    BehaviourHandle handle;
    startResumable(handle, std::make_unique<BehaviourWeaponCurrent>(i32(kWeaponTypeBrowning), 0));
}

void PlayableActor::selectWeapon(i32 type, bool forward) {
    // 0x100E6BE0
    const i32 slot = inventory_ ? inventory_->indexOf(type) : -1;  // 0x1024A360
    Weapon_Entity* weapon = slot >= 0 ? inventory_->weaponOf(slot) : nullptr;
    const i32 selectedType = weapon ? type : -1;

    if (inventory_) inventory_->currentSet(selectedType, forward);  // 0x1024A800
    if (weapon) {
        // The clip from the current type's slot (0x1024A570), unless the unlimited ammunition (off in
        // retail) or an endless clip
        const i32 clip = inventory_->currentCount();
        if (weapon->clipCapacity() != -1) weapon->clipSet(clip);
        if (u32(selectedType - 1) < u32(kWeaponTypeCount)) {
            weaponPickedIndex_ = slot;  // +0xDD0
            weaponPicked_ = weapon;     // +0xDCC

            // With a game player (+0x328), the weapon's six perks as its bits say (0x1019A240 →
            // 0x10054460: each one the weapon can have set or cleared, the pass each time)
            if (player_)
                for (u32 perk = 0; perk < kPerkCount; perk++)
                    weapon->perkSet(perk, player_->perkIs(selectedType, perk));
        }
    }

    weaponIndex_ = slot;       // +0xDDC
    weaponSelected_ = weapon;  // +0xDD8
    switchWeapon();            // 0x100E6890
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

    const i32 slot = inventory_->nextMelee();  // 0x1024A3E0
    if (slot != -1) selectWeapon(inventory_->itemType(slot), true);
}

void PlayableActor::selectPreviousGun() {
    // 0x100E6B80
    if (!inventory_) return;

    if (weaponIndex_ == -1) {
        weaponIndex_ = inventory_->firstWeapon();
        if (weaponIndex_ == -1) return;
    }

    const i32 slot = inventory_->previousGun();  // 0x1024A4C0
    if (slot != -1) selectWeapon(inventory_->itemType(slot), false);
}

void PlayableActor::weaponPrepare(i32 type, bool select, bool sound) {
    // 0x100E5740
    bool held = false;
    if (weaponIndex_ != -1 && weaponSelected_ && inventory_ && inventory_->itemType(weaponIndex_) == type) {
        // 0x10051050 on the weapon selected: its HUD state unless an infinite reserve
        if (weaponSelected_->reserveCapacity() != -1) weaponSelected_->hudStateUpdate();

        // The weapon types that count as held when the weapon selected is already of that type: 1..3, 10,
        // 0xB..0x14 and 0x54 (the list is the DLL's, 0x100E5740): the sound still plays, no new selection is
        // made; any other type leaves here, with neither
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
        SoundInstanceList instances{{0}, 0};
        playSound(kWeaponPrepareSound, instances, -1, -1, 0);  // vt+0x98
    }

    if (select && !held) selectWeapon(type, true);
}

bool PlayableActor::switchOver() const {
    // 0x100E6AC0: not lowering (49, 54); the take-out (30) neither pending nor playing
    const HumanPuppet* humanPuppet = puppet();
    const i32 action = humanPuppet ? humanPuppet->actions().action() : -1;
    if (action == kTakeIn || action == kTakeInFromAim) return false;
    if (action != kTakeOut) return true;

    return !humanPuppet->actions().pending(kTakeOut) && humanPuppet->actions().notPlaying(kTakeOut);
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

    for (i64 index = 0; type == -1; index++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(model, kAiModifierClass, index);
        if (!modifier) break;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (!className) continue;

        const std::string_view name(className);
        if (name != Weapon_Entity::kClassName && name != "rabbids::Weapon_Entity_HandToHand" &&
            name != "rabbids::Weapon_Entity_Disposable")
            continue;

        g_ai_EngineInterface->modelValuesRead(
            modifier,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected reflected(*instance, defaults);
                *static_cast<i32*>(context) = reflected.view().i32Field("m_WeaponType").value_or(-1);
            },
            &type);
        if (type == -1) break;
    }

    if (type == -1) return false;

    AppInventory& application = *inventory_->application();
    if (!application.slotPut(type, clip)) return false;

    const i32 ammunition = Weapon_Entity::ammunitionOf(type);
    if (0 < reserve && u32(ammunition - kFirstAmmunitionItem) < kAmmunitionItemCount) {
        i32 stackSize = 0;
        inventory_->pickableCapacity(ammunition, nullptr, &stackSize);
        if (stackSize < 1) stackSize = reserve;

        for (i32 left = reserve; 0 < left; left -= stackSize)
            application.slotPut(ammunition, left < stackSize ? left : stackSize);
    }

    selectWeapon(type, true);
    return true;
}

}  // namespace Rabbids
