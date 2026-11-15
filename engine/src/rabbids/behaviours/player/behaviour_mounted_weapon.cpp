#include "rabbids/behaviours/player/behaviour_mounted_weapon.h"

#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/drc/mounted_weapon/app_mounted_weapon.h"
#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"
#include "rabbids/interfaces.h"
#include "rabbids/inventory/inventory.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

void zd_BehaviourMountedWeapon::enter(bool) {
    // 0x100F7C50
    exitActionStarted_ = false;
    if (!actor_ || !template_ || !weapon_) return;
    actor_->lowerWeapon(1.0f);
    if (zd_OBJ* waypoint = template_->reachWaypoint()) {
        actor_->placeAt(waypoint->zd_PosGet(), waypoint->zd_SightGet(), waypoint->zd_BankingGet(), false, false, true,
                        true);
    } else {
        const core::Vec3 position = weapon_->object->zd_PosGet() - weapon_->object->zd_SightGet() * 0.2f;
        actor_->placeAt(position, actor_->object->zd_SightGet(), actor_->object->zd_BankingGet(), false, false, true,
                        true);
    }

    if (HumanPuppet* puppet = actor_->puppet())
        if (template_->genericAction() != -1) puppet->playGenericAction(template_->genericAction(), false, false, 0);
    if (DRCManager* manager = DRCManager::instance()) {
        weapon_->activate();
        manager->mountedWeaponOpen();
    }

    initialSight_ = actor_->object->zd_SightGet();
    state_ = 0;
}

i32 zd_BehaviourMountedWeapon::update(f32, bool abort) {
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
                    zd_CamModeParams params;
                    const auto& source = weapon_->enter_.camera();
                    if (source.mode == 4) {
                        params.camMode = 4;
                        params.object = g_ai_EngineInterface->zd_ObjectGet(source.pivot);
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
                if (puppet->actions().zd_NotPlaying(0x17A)) {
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

void zd_BehaviourMountedWeapon::exit(bool) {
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

}  // namespace rabbids
