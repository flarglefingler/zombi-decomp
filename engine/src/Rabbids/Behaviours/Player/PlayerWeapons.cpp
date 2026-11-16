#include "Rabbids/Behaviours/Player/PlayerWeapons.h"

#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Behaviours/Player/PlayerArms.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayerWeapons (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerWeapons.cpp       (no class of its own)
//   PlayerWeapons.cpp        (no class of its own)
//   PlayerWeapons.cpp       (no class of its own)
//   PlayerWeapons.cpp         (no class of its own)

namespace Rabbids {

void BehaviourMountedWeapon::enter(bool) {
    // 0x100F7C50
    exitActionStarted_ = false;
    if (!actor_ || !template_ || !weapon_) return;
    actor_->lowerWeapon(1.0f);
    if (OBJ* waypoint = template_->reachWaypoint()) {
        actor_->placeAt(waypoint->posGet(), waypoint->sightGet(), waypoint->bankingGet(), false, false, true, true);
    } else {
        const Gear::Vec3 position = weapon_->object->posGet() - weapon_->object->sightGet() * 0.2f;
        actor_->placeAt(position, actor_->object->sightGet(), actor_->object->bankingGet(), false, false, true, true);
    }

    if (HumanPuppet* puppet = actor_->puppet())
        if (template_->genericAction() != -1) puppet->playGenericAction(template_->genericAction(), false, false, 0);
    if (DRCManager* manager = DRCManager::instance()) {
        weapon_->activate();
        manager->mountedWeaponOpen();
    }

    initialSight_ = actor_->object->sightGet();
    state_ = 0;
}

i32 BehaviourMountedWeapon::update(f32, bool abort) {
    // 0x101005B0: the app owns aiming/firing; this behaviour owns the actor's animations.
    if (!actor_ || !weapon_ || !template_) return kFailed;
    HumanPuppet* puppet = actor_->puppet();
    CAM_PlayableActorCamera* camera = actor_->camera();
    AppMountedWeapon* app = weapon_->application();
    PlayerManager* controls = PlayerManager::instance();
    const auto& ai = *g_AIFunctionTable;
    i32 result = kRunning;

    switch (state_) {
        case 0:
            exitActionStarted_ = false;
            if (app && (app->flags_ & 0x10)) {
                if (actor_->loweredOrNone() && camera) {
                    CamModeParams params;
                    const auto& source = weapon_->enter_.camera();
                    if (source.mode == 4) {
                        params.camMode = 4;
                        params.object = g_ai_EngineInterface->objectGet(source.pivot);
                        params.firstToThirdTime = source.blendIn;
                        params.thirdToFirstTime = source.blendOut;
                        params.flag2C = true;
                        params.collide = false;
                    }

                    camera->thirdPersonRequest(params);
                }

                if (puppet && puppet->puppetOfKind(2) && puppet->actions().genericDone(0x100001F)) state_ = 1;
            }

            break;
        case 1:
            if (app && app->exit_) {
                state_ = 3;
            } else {
                if (weapon_->action_) ai.MDF_ControlApplySet(weapon_->action_, false);
                if (app) app->bodyBlend();
                if (weapon_->reloadRequested_) {
                    cancelCount_ = 0;
                    Inventory* inventory = actor_->inventory();
                    if (!inventory || !inventory->has(110)) {
                        weapon_->reloadReset(false);
                    } else {
                        weapon_->reloadCamera_ = false;  // 0x1015A3F0 always succeeds
                        state_ = 2;
                    }
                }
            }

            break;
        case 2: {
            const bool cancel = controls && controls->held(10) && controls->changed(10);
            if (controls && controls->held(6) && controls->changed(6)) ++cancelCount_;
            if (cancel || cancelCount_ != 0) {
                cancelCount_ = 0;
                if (puppet && puppet->actions().action() == 0x17A) puppet->stopAction(0x17A);
                weapon_->reloadReset(true);
                state_ = 1;
            } else if (puppet && puppet->actions().action() == 0x17A) {
                if (puppet->actions().notPlaying(0x17A)) {
                    if (Inventory* inventory = actor_->inventory())
                        weapon_->ammunition_ =
                            inventory->mountedWeaponReload(weapon_->ammunition_, weapon_->magazineSize_);
                    weapon_->reloadReset(true);
                    state_ = 1;
                }
            } else {
                if (weapon_->action_) ai.MDF_ControlApplySet(weapon_->action_, true);
                if (puppet) puppet->playAction(0x17A, false, false, 0);
                weapon_->sounds().playItem(10, false, nullptr, 0, false, -1);  // 0x10106050
                if (weapon_->action_) ai.ACT_CurSet(weapon_->action_, 2, 2);  // 0x1015B140
            }

            break;
        }
        case 3: {
            const i32 generic = weapon_->exit_.genericAction();
            if (generic == -1) {
                result = kFailed;
            } else if (weapon_->enter_.camera().mode == 4) {
                if (camera) camera->firstPersonRequest(false);
                result = kDone;
            } else if (!exitActionStarted_) {
                if (puppet) puppet->playGenericAction(generic, false, false, 0);
                exitActionStarted_ = true;
            } else if (puppet && puppet->actions().genericDone(generic)) {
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
        for (i32 kind : {1, 2})
            if (Puppet* puppet = human->puppetOfKind(kind))
                if (puppet->category(5)) puppet->categorySet(0);
        if (human->gait() == 2) actor_->setGait(0);
    }

    actor_->raiseWeapon(true);
    if (CAM_PlayableActorCamera* camera = actor_->camera()) camera->firstPersonRequest(false);
}

namespace {
constexpr i32 kTakeOut = 0x1E;
}

void BehaviourWeaponSwitch::enter(bool) {
    // 0x100F83A0: PA+0xDF8 the weapon in use's type; a type: its selection (0x100E6BE0(type, 1));
    // else mode 0 the next melee weapon (0x100E6B20), mode 1 the previous gun (0x100E6B80)
    PlayableActor* a = actor_;
    if (a) {
        if (Weapon_Entity* w = a->weaponInUse()) a->lastWeaponTypeSet(w->weaponType());
        if (type_ != -1)
            a->selectWeapon(type_, true);
        else if (mode_ == 0)
            a->selectNextMelee();
        else if (mode_ == 1)
            a->selectPreviousGun();
    }

    aimAfter_ = false;
}

i32 BehaviourWeaponSwitch::update(f32, bool abort) {
    // 0x10104290: done once the switch is over (0x100E6AC0); while it isn't, with the aim wanted
    // (0x100DC4B0) and 30 Weapon_TakeOut the puppet's action, +8 and done; else running (done when
    // aborted: the function returns the abort as its bool)
    PlayableActor* a = actor_;
    if (!a || a->switchOver()) return kDone;
    const HumanPuppet* p = a->puppet();
    if (!a->aimWanted() || !p || p->actions().action() != kTakeOut) return abort ? kDone : kRunning;
    aimAfter_ = true;

    return kDone;
}

i32 BehaviourWeaponSwitch::stop(i32 reason) {
    // 0x100F8F40: done with +8: the aim (0x100EB600, its +8 = 0: the take-out's) started
    // (0x10253F60); aborted: failed (no resumption)
    if (reason == kDone) {
        if (aimAfter_ && actor_) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(0);
            BehaviourHandle h;
            actor_->startDirect(h, std::move(aim));
        }
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

void BehaviourWeaponCurrent::enter(bool) {
    // 0x100F69E0: each type that isn't −1 made current (0x1024A800(type, 1)); with its instance's
    // weapon (0x1024A360, 0x100D9000, 0x10169600, 0x100D9140), 0x100E5740(type, 0, +8)
    PlayableActor* a = actor_;
    Inventory* inv = a ? a->inventory() : nullptr;
    if (!inv) return;
    for (const i32 t : types_) {
        if (t == -1) continue;
        inv->currentSet(t, true);
        const i32 i = inv->indexOf(t);
        if (i != -1 && inv->weaponOf(i)) a->weaponPrepare(t, false, sound_);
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
