#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"

#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// The player's weapon behaviours (their classes and what each one does: PlayerWeapons.h): the mounted
// weapon 0x5B, the weapon switch 0x25, the weapon current 0x26 and the weapon clear 0x27.
// Was: behaviour_mounted_weapon.cpp, behaviour_weapon_switch.cpp, behaviour_weapon_current.cpp,
// behaviour_weapon_clear.cpp (Behaviours/Player/).
// Specified in docs/gameplay/firearms.md (the weapon switch, the mounted weapon) and
// docs/gameplay/inventory.md (4.2, 4.3).

namespace Rabbids {

namespace {
// The mounted weapon (0x5B)
// update()'s states (state_)
constexpr i32 kStateMounting = 0;   // waits for the application to be shown (0x101005B0)
constexpr i32 kStateOnTheGun = 1;   // aiming and firing (the application's)
constexpr i32 kStateReloading = 2;  // the reload's action
constexpr i32 kStateLeaving = 3;    // the exit action

constexpr u32 kApplicationShownPhase = 0x10;  // AppMountedWeapon's flags_ (+0xD0): the shown phase
constexpr i32 kCamModeAttachedToObject = 4;  // m_CamMode 4: the camera attached to an object (docs/player.md, Camera)
constexpr i32 kMountedGenericAction = 0x100001F;  // generic action waited on while mounting (puppet action 0x174)
constexpr i32 kMountedReloadAction = 0x17A;  // the puppet's action of the reload (generic 0x1000025 / 0x1000027)
constexpr i32 kMountedReloadSoundItem = 10;  // 0x10106050: the weapon's reload sound item
constexpr i32 kMountedRoundsType = 110;  // the inventory's item type of the mounted gun's rounds (0x101F4350)
constexpr f32 kStandBackDistance = 0.2f;  // the actor stands this far behind the gun without a waypoint

// The puppets' kinds (vt+0x94) and the aim's category and gait
constexpr i32 kFirstPersonPuppetKind = 1;
constexpr i32 kThirdPersonPuppetKind = 2;
constexpr i32 kAimCategory = 5;  // the puppet category of the aim and the mounted gun (docs/gameplay/firearms.md)
constexpr i32 kAimGait = 2;  // the puppet's gait of the aim

// The weapon switch (0x25)
constexpr i32 kTakeOut = 0x1E;  // puppet action 30 Weapon_TakeOut
constexpr i32 kModeNextMelee = 0;  // BehaviourWeaponSwitch's mode: the wheel up, the next melee weapon
constexpr i32 kModePreviousGun = 1;  // the wheel down, the previous gun
}  // namespace

void MountedWeapon::reloadSound() { sounds().playItem(kMountedReloadSoundItem, false, nullptr, 0, false, -1); }

void BehaviourMountedWeapon::enter(bool) {
    // 0x100F7C50
    exitActionStarted_ = false;
    if (!actor_ || !template_ || !weapon_) return;
    actor_->lowerWeapon(1.0f);

    if (OBJ* waypoint = template_->reachWaypoint()) {
        actor_->placeAt(waypoint->posGet(), waypoint->sightGet(), waypoint->bankingGet(), false, false, true, true);
    } else {
        const Gear::Vec3 position = weapon_->object->posGet() - weapon_->object->sightGet() * kStandBackDistance;
        actor_->placeAt(position, actor_->object->sightGet(), actor_->object->bankingGet(), false, false, true, true);
    }

    if (HumanPuppet* puppet = actor_->puppet()) {
        if (template_->genericAction() != -1) puppet->playGenericAction(template_->genericAction(), false, false, 0);
    }

    if (DRCManager* manager = DRCManager::instance()) {
        weapon_->activate();
        manager->mountedWeaponOpen();
    }

    initialSight_ = actor_->object->sightGet();
    state_ = kStateMounting;
}

i32 BehaviourMountedWeapon::update(f32, bool abort) {
    // 0x101005B0: the app owns aiming/firing; this behaviour owns the actor's animations.
    if (!actor_ || !weapon_ || !template_) return kFailed;
    HumanPuppet* puppet = actor_->puppet();
    CAM_PlayableActorCamera* camera = actor_->camera();
    AppMountedWeapon* application = weapon_->application();
    PlayerManager* controls = PlayerManager::instance();
    const auto& aiFunctions = *g_AIFunctionTable;
    i32 result = kRunning;

    switch (state_) {
        case kStateMounting:
            exitActionStarted_ = false;
            if (application && (application->flags_ & kApplicationShownPhase)) {
                if (actor_->loweredOrNone() && camera) {
                    CamModeParams params;
                    const auto& enterCamera = weapon_->enter_.camera();
                    if (enterCamera.mode == kCamModeAttachedToObject) {
                        params.camMode = kCamModeAttachedToObject;
                        params.object = g_ai_EngineInterface->objectGet(enterCamera.pivot);
                        params.firstToThirdTime = enterCamera.blendIn;
                        params.thirdToFirstTime = enterCamera.blendOut;
                        params.flag2C = true;
                        params.collide = false;
                    }

                    camera->thirdPersonRequest(params);
                }

                if (puppet && puppet->puppetOfKind(kThirdPersonPuppetKind) &&
                    puppet->actions().genericDone(kMountedGenericAction)) {
                    state_ = kStateOnTheGun;
                }
            }

            break;
        case kStateOnTheGun:
            if (application && application->exit_) {
                state_ = kStateLeaving;
            } else {
                if (weapon_->action_) aiFunctions.MDF_ControlApplySet(weapon_->action_, false);
                if (application) application->bodyBlend();
                if (weapon_->reloadRequested_) {
                    cancelCount_ = 0;
                    Inventory* inventory = actor_->inventory();
                    if (!inventory || !inventory->has(kMountedRoundsType)) {
                        weapon_->reloadReset(false);
                    } else {
                        weapon_->reloadCamera_ = false;  // 0x1015A3F0 always succeeds
                        state_ = kStateReloading;
                    }
                }
            }

            break;
        case kStateReloading: {
            const bool cancel =
                controls && controls->held(action::InteractPrimary) && controls->changed(action::InteractPrimary);
            if (controls && controls->held(action::Fire) && controls->changed(action::Fire)) ++cancelCount_;

            if (cancel || cancelCount_ != 0) {
                cancelCount_ = 0;
                if (puppet && puppet->actions().action() == kMountedReloadAction) {
                    puppet->stopAction(kMountedReloadAction);
                }

                weapon_->reloadReset(true);
                state_ = kStateOnTheGun;
            } else if (puppet && puppet->actions().action() == kMountedReloadAction) {
                if (puppet->actions().notPlaying(kMountedReloadAction)) {
                    if (Inventory* inventory = actor_->inventory())
                        weapon_->ammunition_ =
                            inventory->mountedWeaponReload(weapon_->ammunition_, weapon_->magazineSize_);

                    weapon_->reloadReset(true);
                    state_ = kStateOnTheGun;
                }
            } else {
                if (weapon_->action_) aiFunctions.MDF_ControlApplySet(weapon_->action_, true);
                if (puppet) puppet->playAction(kMountedReloadAction, false, false, 0);
                weapon_->reloadSound();
                CoopLink::mountedEvent(weapon_->object->saveKeyGet(), CoopLink::MountEvent::Reload,
                                       weapon_->ammunition_);
                if (weapon_->action_) aiFunctions.ACT_CurSet(weapon_->action_, 2, 2);  // 0x1015B140
            }

            break;
        }
        case kStateLeaving: {
            const i32 exitAction = weapon_->exit_.genericAction();
            if (exitAction == -1) {
                result = kFailed;
            } else if (weapon_->enter_.camera().mode == kCamModeAttachedToObject) {
                if (camera) camera->firstPersonRequest(false);
                result = kDone;
            } else if (!exitActionStarted_) {
                if (puppet) puppet->playGenericAction(exitAction, false, false, 0);
                exitActionStarted_ = true;
            } else if (puppet && puppet->actions().genericDone(exitAction)) {
                result = kDone;
            }

            break;
        }
    }

    return abort ? kAborted : result;
}

void BehaviourMountedWeapon::exit(bool) {
    // 0x100F97E0: both puppet categories, then gait, weapon and camera handback.
    if (!actor_ || !weapon_) return;
    if (DRCManager* manager = DRCManager::instance()) {
        manager->mountedWeaponClose();
        weapon_->exitRequest();
    }

    if (HumanPuppet* human = actor_->puppet()) {
        for (i32 kind : {kFirstPersonPuppetKind, kThirdPersonPuppetKind}) {
            if (Puppet* puppet = human->puppetOfKind(kind)) {
                if (puppet->category(kAimCategory)) puppet->categorySet(0);
            }
        }

        if (human->gait() == kAimGait) actor_->setGait(0);
    }

    actor_->raiseWeapon(true);
    if (CAM_PlayableActorCamera* camera = actor_->camera()) camera->firstPersonRequest(false);
}

void BehaviourWeaponSwitch::enter(bool) {
    // 0x100F83A0: PA+0xDF8 the weapon in use's type; a type: its selection (0x100E6BE0(type, 1));
    // else mode 0 the next melee weapon (0x100E6B20), mode 1 the previous gun (0x100E6B80)
    PlayableActor* actor = actor_;
    if (actor) {
        if (Weapon_Entity* weaponInUse = actor->weaponInUse()) actor->lastWeaponTypeSet(weaponInUse->weaponType());

        if (type_ != -1)
            actor->selectWeapon(type_, true);
        else if (mode_ == kModeNextMelee)
            actor->selectNextMelee();
        else if (mode_ == kModePreviousGun)
            actor->selectPreviousGun();
    }

    aimAfter_ = false;
}

i32 BehaviourWeaponSwitch::update(f32, bool abort) {
    // 0x10104290: done once the switch is over (0x100E6AC0); while it isn't, with the aim wanted
    // (0x100DC4B0) and 30 Weapon_TakeOut the puppet's action, +8 and done; else running (done when
    // aborted: the function returns the abort as its bool)
    PlayableActor* actor = actor_;
    if (!actor || actor->switchOver()) return kDone;

    const HumanPuppet* puppet = actor->puppet();
    if (!actor->aimWanted() || !puppet || puppet->actions().action() != kTakeOut) return abort ? kDone : kRunning;
    aimAfter_ = true;

    return kDone;
}

i32 BehaviourWeaponSwitch::stop(i32 reason) {
    // 0x100F8F40: done with +8: the aim (0x100EB600, its +8 = 0: the take-out's) started
    // (0x10253F60); aborted: failed (no resumption)
    if (reason == kDone) {
        if (aimAfter_ && actor_) {
            auto aimBehaviour = std::make_unique<BehaviourAim>();
            aimBehaviour->modeSet(0);

            BehaviourHandle handle;
            actor_->startDirect(handle, std::move(aimBehaviour));
        }
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

void BehaviourWeaponCurrent::enter(bool) {
    // 0x100F69E0: each type that isn't −1 made current (0x1024A800(type, 1)); with its instance's
    // weapon (0x1024A360, 0x100D9000, 0x10169600, 0x100D9140), 0x100E5740(type, 0, +8)
    PlayableActor* actor = actor_;
    Inventory* inventory = actor ? actor->inventory() : nullptr;
    if (!inventory) return;

    for (const i32 type : types_) {
        if (type == -1) continue;

        inventory->currentSet(type, true);
        const i32 index = inventory->indexOf(type);
        if (index != -1 && inventory->weaponOf(index)) actor->weaponPrepare(type, false, sound_);
    }
}

i32 BehaviourWeaponCurrent::update(f32, bool abort) {
    // 0x100FA8B0: done once the switch is over (0x100E6AC0); else aborted on abort
    if (!actor_ || actor_->switchOver()) return kDone;
    return abort ? kAborted : kRunning;
}

void BehaviourWeaponClear::enter(bool) {
    // 0x100F7F40: repeatedly remove the first weapon. Inventory::remove also removes its app slot.
    Inventory* inventory = actor_ ? actor_->inventory() : nullptr;
    if (!inventory) return;

    for (i32 index = inventory->firstWeapon(); index != -1; index = inventory->firstWeapon()) {
        const i32 type = inventory->itemType(index);
        actor_->weaponRemove(index);
        inventory->remove(type, index);
    }
}

i32 BehaviourWeaponClear::update(f32, bool abort) {
    // 0x100FA8B0, shared with behaviour 0x26.
    if (!actor_ || actor_->switchOver()) return kDone;
    return abort ? kAborted : kRunning;
}

}  // namespace Rabbids
