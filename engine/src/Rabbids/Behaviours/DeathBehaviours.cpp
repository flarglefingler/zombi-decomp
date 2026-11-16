#include "Rabbids/Behaviours/DeathBehaviours.h"

#include <algorithm>

#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Camera/cam_base_camera.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

// The behaviours of a dead actor.
//   BehaviourDeath  slot 2: sets the health to 0, starts the actor's death and switches the puppet's soft collision
//                   off every frame; for the Nursery jammer it also runs the BoohDeath and BOUH scare phases (the
//                   player's camera follows her CamProp1) before releasing the corpse
//   BehaviourDecay  slot 3: the released corpse's decay, a 7 second clock after which the behaviour is done
// Was: behaviour_death.cpp (BehaviourDeath), behaviour_decay.cpp (BehaviourDecay).
// Docs: docs/player.md, Behaviours; docs/gameplay/zombies.md 4.4; docs/gameplay/zombie_types.md 8.4 (the jammer's
// death, the corpse-scare restoration).
namespace Rabbids {

namespace {

// The jammer's generic actions (the Nursery jammer's death, docs/gameplay/zombie_types.md 8.4)
constexpr i32 kBoohDeathGenericAction = 0x10001E;  // her death scream, played by the death's enter (0x10262980)
constexpr i32 kBoohScareGenericAction =
    0x10001F;  // the BOUH scare, played once a scan or a search starts it (0x10262D80)

// The player's action while the jammer screams: action 353, `Scanner_Scary` (the first-person puppet's)
constexpr i32 kScannerScaryAction = 0x161;

constexpr i32 kLyingCategory = 2;             // the puppet's category of a body lying down (vt+0x120)
constexpr i32 kFollowModePuppet = 2;          // +0x1A4: the puppet drives the actor
constexpr i32 kSignalLieDown = 0x1776;        // signal list 6006: the puppet goes to the lying category

// The bone the scare's camera and torch follow, CamProp1 (0x9FD413BF), as the AI table takes a hash
constexpr u32 kCamProp1Bone = 0x9FD413BF;

// The camera slot a search borrows for the scanner's own camera, and the display target it gets
constexpr u32 kScannerCameraSlot = 1;
constexpr i32 kScannerDisplayTarget = 2;

// m_CamMode 3: the camera takes its own angle and offset (cam_mode_params.h)
constexpr i32 kCamModeAngleOffset = 3;

// The BOUH phase's updates are counted from 0: the first two let the new action's skeleton settle, and from the
// third on the camera has the frame set directly instead of the mode requested
constexpr i32 kLastSettlingUpdate = 1;
constexpr i32 kFirstFrameSetUpdate = 3;

// The game flow's mask of the players FIRe draws (0x101A0990; bit n player n, docs/engine.md, docs/formats/video.md)
constexpr u32 kPlayersShown = 0x3F7;   // the normal mask (restored when the scare is over)
constexpr u32 kPlayersHidden = 0x240;  // a hiding event's or a cinematic's mask, set while the search scares

// The modifier classes of an object (OBJ_MDFGet, OBJ_MdfCountGetByType)
constexpr i64 kMotion = 0x44;  // the MOTION component's class
constexpr i64 kZde = 0x13;     // the ZDE zone modifiers

// The decay's clock (the literal 0x40E00000, not the reflected m_DecayDuration)
constexpr f32 kDecayTime = 7.0f;

Player* scarePlayer() {
    // 0x102DB610(…, 4): the active state-0 game player whose actor exists.
    PlayerManager* manager = PlayerManager::instance();
    Player* player = manager ? manager->slot(0) : nullptr;
    return player && player->state == 0 && player->actor ? player : nullptr;
}

// The scanner: the DRC manager's aim application (0x1002FC80)
APPAim* scanner() {
    DRCManager* manager = DRCManager::instance();
    return manager ? dynamic_cast<APPAim*>(manager->applicationAt(DRCManager::kAim)) : nullptr;
}

void playersVisible(bool shown) {
    if (GameFlow* flow = GameFlow::instance()) flow->firePlayersSet(shown ? kPlayersShown : kPlayersHidden);
}

}  // namespace

void BehaviourDeath::enter(bool) {
    // 0x10262980
    owner_->healthSet(0.0f, false, true);  // vt+0xE0(0, 0, 1)
    state_ = kPhaseNone;
    scareUpdate_ = -1;
    scannerCamera_ = nullptr;
    jammerCamera_ = Gear::Mat4{};
    owner_->deathStart();  // vt+0x1A8
    started_ = false;

    // The enemy puppet's (vt+0xA4) blood mouth stopped (its m_CharacterVFX's 0x10265500)
    if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) enemy->effects().mouthStop();

    if (Puppet* puppet = owner_->puppet())
        if (sharedLib::SoftCol* softCol = puppet->softColGet()) softCol->applySet(false);  // vt+0xE0, 0x10012C80(0)

    // A jammer (her object's rabbids::BunnyActor, 0x10049490, +0x478): her puppet's action stopped
    // (0x1025BFC0) and her BoohDeath played (0x1025BF90(0x10001E, 0, 1)), the actor following its
    // puppet (+0x1A4 = 2), her first puppet in category 2 (vt+0x94(0)'s vt+0x120), the phase 1
    // (+8). The saved BOUH camera frame starts at identity (+0x10).
    auto* jammer = instanceOf<BunnyActor>(owner_->object);
    if (owner_->enemyPuppet() && jammer && jammer->jammer()) {
        if (Puppet* puppet = owner_->puppet()) {
            puppet->stopAction(puppet->actions().action());
            puppet->playGenericAction(kBoohDeathGenericAction, false, true, 0);
        }

        owner_->followModeSet(kFollowModePuppet);

        if (Puppet* first = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr)
            first->categorySet(kLyingCategory);

        state_ = kPhaseBoohDeath;
    }
}

i32 BehaviourDeath::update(f32 dt, bool abort) {
    // 0x10262D80: invoke the actor's death delegates once, when vt+0x184 allows the death clock.
    if (!started_ && owner_->deathClockOn()) {
        started_ = true;
        owner_->deathCallbacksRun();
    }

    owner_->deadUpdate(dt);

    Puppet* puppet = owner_->puppet();
    if (puppet) {
        if (sharedLib::SoftCol* softCol = puppet->softColGet()) {
            softCol->applySet(false);  // 0x10012C80(0)
            softCol->bitsSet(8, 0);    // 0x10012CC0(8, 0)
        }
    }

    // 0x10262D80: a NeedBooh jammer waits for a scan/search, plays the
    // scare through CamProp1, then marks her death finished and starts decay.
    if (state_ > kPhaseNone && owner_->enemyPuppet()) {
        auto* jammer = instanceOf<BunnyActor>(owner_->object);
        const auto* scan = instanceOf<ScannerPickable>(owner_->object);
        if (scan && jammer) {
            bool finished = false;
            if (state_ == kPhaseBoohDeath) {
                if (!jammer->jammerDeathHandled() && puppet && puppet->actions().genericDone(kBoohDeathGenericAction)) {
                    finished = !jammer->jammerNeedBooh();
                    jammer->jammerDeathHandledSet();
                }

                if (scan->scanning() || jammer->jammerSearched()) {
                    if (!jammer->jammerNeedBooh())
                        finished = true;
                    else
                        jammerStart(*jammer);
                }
            } else if (state_ == kPhaseBouh) {
                finished = jammerUpdate(*jammer);
            }

            if (finished) {
                owner_->followModeSet(0);
                owner_->deathDurationSet(0.0f);
                jammer->jammerFinishedSet();
                jammer->jammerDeathHandledSet();

                if (Puppet* first = puppet ? puppet->puppetOfKind(0) : nullptr) first->categorySet(kLyingCategory);

                state_ = kPhaseNone;
            }
        }
    }

    if (puppet && puppet->signalNow(kSignalLieDown)) puppet->categorySet(kLyingCategory);  // signal list 6006
    return abort ? kAborted : kRunning;
}

void BehaviourDeath::jammerStart(BunnyActor& jammer) {
    // 0x10262D80, phase 1. The scanner's own camera stays displayed while
    // scanning; a search instead temporarily uses that camera in slot 1.
    if (Puppet* puppet = owner_->puppet()) puppet->playGenericAction(kBoohScareGenericAction, false, true, 0);

    if (Player* player = scarePlayer()) {
        APPAim* app = scanner();
        if (app && !app->shown()) {
            scannerCamera_ = player->cameras[kScannerCameraSlot];
            player->cameraSet(kScannerCameraSlot, instanceOf<CAM_BaseCamera>(app->object));

            if (player->cameras[kScannerCameraSlot])
                player->cameras[kScannerCameraSlot]->displayTarget = kScannerDisplayTarget;

            if (ViewportManager* views = ViewportManager::instance()) views->layout();
        }

        if (Puppet* puppet = player->actor->puppet()) puppet->playAction(kScannerScaryAction, false, false, 0);

        if (CAM_PlayableActorCamera* camera = player->actor->camera()) camera->object->matrixGetM44(&jammerCamera_);
    }

    jammer.jammerDeathHandledSet();
    scareUpdate_ = -1;
    state_ = kPhaseBouh;
}

bool BehaviourDeath::jammerUpdate(BunnyActor& jammer) {
    // 0x10262D80, phase 2. The first two updates let the new action's
    // skeleton settle before reading its CamProp1 (0x9FD413BF).
    ++scareUpdate_;
    Puppet* puppet = owner_->puppet();
    const bool done = puppet && puppet->actions().genericDone(kBoohScareGenericAction);
    Player* player = scarePlayer();

    if (!done) {
        if (scareUpdate_ <= kLastSettlingUpdate || !player) return false;

        // 0x10273DD0 uses SKL_GlobalGet, not the owner-space
        // 0x10273E90 helper. A missing bone leaves the identity frame.
        Gear::Mat4 frame;
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (ai.SKL_BoneExists(puppet->skeleton(), i64(i32(kCamProp1Bone))) != 0)
            ai.SKL_GlobalGet(puppet->skeleton(), i64(i32(kCamProp1Bone)), &frame);

        APPAim* app = scanner();
        if (app) {
            if (!app->shown()) playersVisible(false);
            app->object->matrixSetM44(&frame);
        }

        PlayableActor& actor = *player->actor;
        if (CAM_PlayableActorCamera* camera = actor.camera()) {
            if (scareUpdate_ < kFirstFrameSetUpdate) {
                CamModeParams params;
                params.camMode = kCamModeAngleOffset;
                params.angle = matrixAngles(frame);
                params.offset = Gear::Vec3{frame.m[12], frame.m[13], frame.m[14]} - actor.puppet()->object->posGet();
                camera->thirdPersonRequest(params);
            } else {
                camera->globalFrameSet(frame, true);
            }

            Gear::Mat4 torch = frame;
            const Gear::Vec3 offset = jammer.jammerTorchOffset();
            const Gear::Vec3 rotations = jammer.jammerTorchRotations();
            const Gear::Vec3 position = torch.transformPoint(offset);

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
                player->cameraSet(kScannerCameraSlot, scannerCamera_);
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
    if (Puppet* puppet = owner_->puppet()) soundListStop(puppet->ownSounds());  // 0x10274FF0 on +0x1B4
}

void BehaviourDecay::enter(bool) {
    // 0x10262B30: the first puppet's controller and zones stop applying. The
    // other MOTION entities keep simulating, but their shapes stop answering queries.
    Puppet* firstPuppet = owner_->puppet();
    firstPuppet = firstPuppet ? firstPuppet->puppetOfKind(0) : nullptr;
    if (firstPuppet) {
        if (auto* softCol = firstPuppet->softColGet()) softCol->applySet(false);

        const auto& ai = *g_AIFunctionTable;
        const i64 motionCount = ai.OBJ_MdfCountGetByType(firstPuppet->object, kMotion);
        for (i64 i = 0; i < motionCount; ++i) {
            MDF* modifier = ai.OBJ_MDFGet(firstPuppet->object, kMotion, i);
            if (!modifier) continue;

            if (i == 0) {
                ai.MDF_ControlApplySet(modifier, 0);
            } else if (auto* entity = g_physics_Interface ? g_physics_Interface->entityGet(modifier) : nullptr) {
                for (u32 b = 0; b < entity->bodyCountGet(); ++b)
                    if (auto* body = entity->bodyGet(b)) body->queryFlagsSet(0);
            }
        }

        const i64 zoneCount = ai.OBJ_MdfCountGetByType(firstPuppet->object, kZde);
        for (i64 i = 0; i < zoneCount; ++i)
            if (MDF* zone = ai.OBJ_MDFGet(firstPuppet->object, kZde, i)) ai.MDF_ControlApplySet(zone, 0);
    }

    clock_ = kDecayTime;  // literal 0x40E00000, not the reflected m_DecayDuration
    owner_->decayStart();
}

i32 BehaviourDecay::update(f32 dt, bool abort) {
    // 0x10263440
    owner_->decayUpdate();
    clock_ = std::max(0.0f, clock_ - dt);

    if (abort) return kAborted;
    return clock_ == 0 ? kDone : kRunning;
}

void BehaviourDecay::exit(bool) {
    // 0x10262D50
    if (Puppet* enemyPuppet = owner_->enemyPuppet()) enemyPuppet->effectsReset(false);
    owner_->decayEnd();
}

}  // namespace Rabbids
