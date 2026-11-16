#include "Rabbids/Behaviours/behaviour_death.h"

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Puppet/soft_col.h"

#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Math/matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void BehaviourDeath::enter(bool) {
    // 0x10262980
    owner_->healthSet(0.0f, false, true);  // vt+0xE0(0, 0, 1)
    state_ = 0;
    f0C_ = -1;
    scannerCamera_ = nullptr;
    jammerCamera_ = core::Mat4{};
    owner_->deathStart();  // vt+0x1A8
    started_ = false;

    // The enemy puppet's (vt+0xA4) blood mouth stopped (its m_CharacterVFX's 0x10265500)
    if (auto* e = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) e->effects().mouthStop();
    if (Puppet* p = owner_->puppet())
        if (sharedLib::SoftCol* s = p->softColGet()) s->applySet(false);  // vt+0xE0, 0x10012C80(0)

    // A jammer (her object's rabbids::BunnyActor, 0x10049490, +0x478): her puppet's action stopped
    // (0x1025BFC0) and her BoohDeath played (0x1025BF90(0x10001E, 0, 1)), the actor following its
    // puppet (+0x1A4 = 2), her first puppet in category 2 (vt+0x94(0)'s vt+0x120), the phase 1
    // (+8). The saved BOUH camera frame starts at identity (+0x10).
    auto* jammer = instanceOf<BunnyActor>(owner_->object);
    if (owner_->enemyPuppet() && jammer && jammer->jammer()) {
        if (Puppet* p = owner_->puppet()) {
            p->stopAction(p->actions().action());
            p->playGenericAction(0x10001E, false, true, 0);
        }

        owner_->followModeSet(2);
        if (Puppet* first = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr) first->categorySet(2);
        state_ = 1;
    }
}

i32 BehaviourDeath::update(f32 dt, bool abort) {
    // 0x10262D80: invoke the actor's death delegates once, when vt+0x184 allows the death clock.
    if (!started_ && owner_->deathClockOn()) {
        started_ = true;
        owner_->deathCallbacksRun();
    }

    owner_->deadUpdate(dt);
    Puppet* p = owner_->puppet();
    if (p) {
        if (sharedLib::SoftCol* s = p->softColGet()) {
            s->applySet(false);  // 0x10012C80(0)
            s->bitsSet(8, 0);    // 0x10012CC0(8, 0)
        }
    }

    // 0x10262D80: a NeedBooh jammer waits for a scan/search, plays the
    // scare through CamProp1, then marks her death finished and starts decay.
    if (state_ > 0 && owner_->enemyPuppet()) {
        auto* jammer = instanceOf<BunnyActor>(owner_->object);
        const auto* scan = instanceOf<ScannerPickable>(owner_->object);
        if (scan && jammer) {
            bool finished = false;
            if (state_ == 1) {
                if (!jammer->jammerDeathHandled() && p && p->actions().genericDone(0x10001E)) {
                    finished = !jammer->jammerNeedBooh();
                    jammer->jammerDeathHandledSet();
                }

                if (scan->scanning() || jammer->jammerSearched()) {
                    if (!jammer->jammerNeedBooh())
                        finished = true;
                    else
                        jammerStart(*jammer);
                }
            } else if (state_ == 2) {
                finished = jammerUpdate(*jammer);
            }

            if (finished) {
                owner_->followModeSet(0);
                owner_->deathDurationSet(0.0f);
                jammer->jammerFinishedSet();
                jammer->jammerDeathHandledSet();
                if (Puppet* first = p ? p->puppetOfKind(0) : nullptr) first->categorySet(2);
                state_ = 0;
            }
        }
    }

    if (p && p->signalNow(0x1776)) p->categorySet(2);  // signal list 6006
    return abort ? kAborted : kRunning;
}

namespace {
Player* scarePlayer() {
    // 0x102DB610(…, 4): the active state-0 game player whose actor exists.
    PlayerManager* manager = PlayerManager::instance();
    Player* player = manager ? manager->slot(0) : nullptr;
    return player && player->state == 0 && player->actor ? player : nullptr;
}

APPAim* scanner() {
    DRCManager* manager = DRCManager::instance();
    return manager ? dynamic_cast<APPAim*>(manager->applicationAt(0x12)) : nullptr;
}

void playersVisible(bool shown) {
    if (GameFlow* flow = GameFlow::instance()) flow->firePlayersSet(shown ? 0x3F7 : 0x240);
}
}  // namespace

void BehaviourDeath::jammerStart(BunnyActor& jammer) {
    // 0x10262D80, phase 1. The scanner's own camera stays displayed while
    // scanning; a search instead temporarily uses that camera in slot 1.
    if (Puppet* puppet = owner_->puppet()) puppet->playGenericAction(0x10001F, false, true, 0);
    if (Player* player = scarePlayer()) {
        APPAim* app = scanner();
        if (app && !app->shown()) {
            scannerCamera_ = player->cameras[1];
            player->cameraSet(1, instanceOf<CAM_BaseCamera>(app->object));
            if (player->cameras[1]) player->cameras[1]->displayTarget = 2;
            if (ViewportManager* views = ViewportManager::instance()) views->layout();
        }

        if (Puppet* puppet = player->actor->puppet()) puppet->playAction(0x161, false, false, 0);
        if (CAM_PlayableActorCamera* camera = player->actor->camera()) camera->object->matrixGetM44(&jammerCamera_);
    }

    jammer.jammerDeathHandledSet();
    f0C_ = -1;
    state_ = 2;
}

bool BehaviourDeath::jammerUpdate(BunnyActor& jammer) {
    // 0x10262D80, phase 2. The first two updates let the new action's
    // skeleton settle before reading its CamProp1 (0x9FD413BF).
    ++f0C_;
    Puppet* puppet = owner_->puppet();
    const bool done = puppet && puppet->actions().genericDone(0x10001F);
    Player* player = scarePlayer();

    if (!done) {
        if (f0C_ <= 1 || !player) return false;

        // 0x10273DD0 uses SKL_GlobalGet, not the owner-space
        // 0x10273E90 helper. A missing bone leaves the identity frame.
        core::Mat4 frame;
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (ai.SKL_BoneExists(puppet->skeleton(), i64(i32(0x9FD413BF))) != 0)
            ai.SKL_GlobalGet(puppet->skeleton(), i64(i32(0x9FD413BF)), &frame);
        APPAim* app = scanner();
        if (app) {
            if (!app->shown()) playersVisible(false);
            app->object->matrixSetM44(&frame);
        }

        PlayableActor& actor = *player->actor;
        if (CAM_PlayableActorCamera* camera = actor.camera()) {
            if (f0C_ < 3) {
                CamModeParams params;
                params.camMode = 3;
                params.angle = matrixAngles(frame);
                params.offset = core::Vec3{frame.m[12], frame.m[13], frame.m[14]} - actor.puppet()->object->posGet();
                camera->thirdPersonRequest(params);
            } else {
                camera->globalFrameSet(frame, true);
            }

            core::Mat4 torch = frame;
            const core::Vec3 offset = jammer.jammerTorchOffset();
            const core::Vec3 rotations = jammer.jammerTorchRotations();
            const core::Vec3 position = torch.transformPoint(offset);

            torch.m[12] = position.x;
            torch.m[13] = position.y;
            torch.m[14] = position.z;
            rotateLocalZ(torch, rotations.z);
            rotateLocalX(torch, rotations.x);
            rotateLocalY(torch, rotations.y);
            actor.flashLightMatrixSet(torch);
        }

        return false;
    }

    if (player) {
        if (CAM_PlayableActorCamera* camera = player->actor->camera()) {
            APPAim* app = scanner();
            if (app && !app->shown()) {
                camera->firstPersonRequest(true);
                playersVisible(true);
                player->cameraSet(1, scannerCamera_);
                if (ViewportManager* views = ViewportManager::instance()) views->layout();
            } else {
                camera->globalFrameSet(jammerCamera_, true);
            }
        }
    }

    return true;
}

void BehaviourDeath::exit(bool) {
    // 0x10262D00
    if (Puppet* p = owner_->puppet()) soundListStop(p->ownSounds());  // 0x10274FF0 on +0x1B4
}

}  // namespace rabbids
