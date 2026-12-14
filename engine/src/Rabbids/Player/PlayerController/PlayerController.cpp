// The PlayableActor's controller: the machine of the player's locomotion (0x100EC890) and its states' callbacks (the
// explore, which reads the move and look input and dispatches walk / run / idle / crouch-in; the walk, run and
// crouch-in starts; the ladder's input; the locked and forced-move states; the fatal-fall fallback) and the d-pad
// inventory's blanking. The look input and its state are PlayerControllerLook.cpp, the weapon part
// PlayerControllerWeapon.cpp. docs/player.md, The controller.
// Was: player_controller.cpp
#include "Rabbids/Player/PlayerController/PlayerController.h"

#include <cmath>

#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {
// The machine's states (0x100EC890)
enum : i32 {
    kRoot = 4,
    kNoPad = 6,
    kLadder = 7,
    kLocked = 8,
    kForcedMove = 9,
    kFall = 0xA,
    kExplore = 0xB,
    kIdle = 0xC,
    kIdleSlowing = 0xD,
    kIdleStopped = 0xE,
    kWalk = 0xF,
    kRun = 0x10,
    kCrouchIn = 0x11,
};

// The explore's events (FUN_100144F0)
enum : i32 { kEventWalk = 6, kEventRun = 7, kEventIdle = 8, kEventCrouchIn = 9 };

// The player manager's HUD flags (+0x11E8) bit that 0x100EBD30 tests and clears: set, the weapon display and the
// d-pad inventory are blanked once. [I] named by what the controller does with it (PlayableActorHud.cpp sets it)
constexpr u32 kHudFlagBlankInventory = 4;

// The d-pad inventory blanked: the first argument 0 (hidden), the four counts 0 and the four icons 5, the blank icon
// (0x1012EB30; Hud.h)
constexpr i32 kBlankInventoryIcon = 5;

// The ladder's input (0x100EDB40)
constexpr f32 kLadderStickDeadZone = 0.2f;          // an axis under it: dropped (move stick) or curved (look)
constexpr f32 kLadderLookCurveScale = 5.0f;         // the look stick under the dead zone: 0.2 (5 v)^3
constexpr f32 kLadderLookCurveGain = 0.2f;          // the same curve's factor
constexpr f32 kLadderMouseCountsPerUnit = 6000.0f;  // the mouse's offset grows by 1/6000 a count (0x1032AF54)

// The ladder behaviour's downward actions (0x100F6840, the index table 0x100F6890 over 313..323)
constexpr i32 kLadderDownStepFirst = 313;
constexpr i32 kLadderDownStepSecond = 314;
constexpr i32 kLadderDownRangeFirst = 317;
constexpr i32 kLadderDownRangeLast = 323;

// The speed and turn rates at most this far from 0 are a stopped player (0x100ED7E0)
constexpr f32 kStoppedRate = 0.0001f;
}  // namespace

PlayerController::PlayerController(PlayableActor& actor) : actor_(actor) {
    reset();  // the actor's controller set (0x10255990) runs vt+8 once the controller is linked

    // 0x100EC890: the states, root first (a parent's first child its default), then the
    // transitions in the order they're added (the order a state tries them).
    auto exit = [this](f32) { subStateExit(); };
    machine_.stateAdd(kRoot, -1);
    machine_.stateAdd(kNoPad, kRoot);
    machine_.stateAdd(kLadder, kRoot, [this](f32) { ladderEnter(); }, exit, [this](f32 dt) { ladderUpdate(dt); });
    machine_.stateAdd(kLocked, kRoot, {}, {}, [this](f32 dt) { lockedUpdate(dt); });
    machine_.stateAdd(kForcedMove, kRoot, {}, {}, [this](f32) { forcedMoveUpdate(); });
    machine_.stateAdd(kExplore, kRoot, {}, [this](f32) { exploreExit(); }, [this](f32 dt) { exploreUpdate(dt); });
    machine_.stateAdd(kIdle, kExplore);
    machine_.stateAdd(kIdleSlowing, kIdle);
    machine_.stateAdd(kIdleStopped, kIdle, [this](f32 dt) { idleStoppedEnter(dt); });
    machine_.stateAdd(kWalk, kExplore, [this](f32) { walkState(); }, exit, [this](f32) { walkState(); });
    machine_.stateAdd(kRun, kExplore, {}, exit, [this](f32) { runState(); });
    machine_.stateAdd(kCrouchIn, kExplore, {}, exit, [this](f32) { crouchInState(); });

    machine_.stateAdd(kFall, kRoot, [this](f32) { fallEnter(); });

    // 0x100ED930 / 0x100ED900: the player has a pad (its +0x34) and an actor. [I] The player's slot
    // always does once made.
    auto hasPad = [this] { return actor_.player() != nullptr; };
    auto ladder = [this] { return actor_.isRunning(kBehaviourLadder); };  // 0x100ED970

    // 0x100ED8C0 / 0x100ED890: neither the walk nor the U-turn may start (forced): a behaviour of
    // priority 4 or more (5 for the U-turn) is pending or running
    auto locomotion = [this] { return actor_.canDo(kBehaviourWalk, true) || actor_.canDo(kBehaviourUTurn, true); };
    constexpr i32 kTick = StateMachine::kTick;
    machine_.transitionAdd(kRoot, kNoPad, kTick, [hasPad] { return !hasPad(); });
    machine_.transitionAdd(kNoPad, kExplore, kTick, hasPad);
    machine_.transitionAdd(kExplore, kLadder, kTick, ladder);
    machine_.transitionAdd(kLocked, kLadder, kTick, ladder);
    machine_.transitionAdd(kLadder, kExplore, kTick, [ladder] { return !ladder(); });
    machine_.transitionAdd(kExplore, kLocked, kTick, [locomotion] { return !locomotion(); });
    machine_.transitionAdd(kLocked, kExplore, kTick, locomotion);
    machine_.transitionAdd(kExplore, kIdle, kEventIdle);
    machine_.transitionAdd(kExplore, kWalk, kEventWalk);
    machine_.transitionAdd(kExplore, kCrouchIn, kEventCrouchIn);
    machine_.transitionAdd(kExplore, kRun, kEventRun);
    machine_.transitionAdd(kIdleSlowing, kIdleStopped, kTick, [this] { return stopped(); });

    // 0x100EDA40 / 0x100ED7B0: a queued event command takes control;
    // hand it back once the queue and behaviour 0x19 are both gone.
    machine_.transitionAdd(kExplore, kForcedMove, kTick, [this] { return actor_.forcedMovePending(); });
    machine_.transitionAdd(kForcedMove, kExplore, kTick,
                           [this] { return !actor_.forcedMovePending() && !actor_.isRunning(kBehaviourForcedMove); });

    // 0x100ED9B0: start the fatal-fall fallback only when its behavior may run.
    machine_.transitionAdd(kExplore, kFall, kTick,
                           [this] { return actor_.fatalFall() && actor_.canDo(kBehaviourFatalFall, false); });

    // 0x100ED790: return once behavior 0x29 is no longer running.
    machine_.transitionAdd(kFall, kExplore, kTick, [this] { return !actor_.isRunning(kBehaviourFatalFall); });

    // 0x10014660: started (leaf 6, the first child of the root)
    machine_.start();
}

void PlayerController::fallEnter() {
    // 0x100ED710: record the life now, without posting the normal death-screen event.
    if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(2, false);
    BehaviourHandle handle;
    actor_.startResumable(handle, kBehaviourFatalFall);
}

void PlayerController::forcedMoveUpdate() {
    // 0x100EE240: local handles are released after the resumable start.
    const bool pending = actor_.forcedMovePending();
    if (pending ? !actor_.canDo(kBehaviourForcedMove, false) : !actor_.isRunning(kBehaviourForcedMove)) return;
    BehaviourHandle handle;
    actor_.startResumable(handle, pending ? kBehaviourForcedMove : kBehaviourForcedMoveEnd);
}

void PlayerController::update(f32 dt, const ControlInput& input) {
    // 0x100F4380: the keyboard input's (DAT_1035C184) recentring first (0x10004500)
    // Co-op keeps ticking the controller while the pause menu owns the cursor.
    const GameFlow* flow = GameFlow::instance();
    if (!flow || !(flow->flags() & GameFlow::kFlagPaused)) {
        if (const PlayerManager* playerManager = PlayerManager::instance()) playerManager->mouseRecentre();
    }
    in_ = &input;
    machine_.tick(dt);  // 0x10014800
    dpadInventoryUpdate();
}

void PlayerController::dpadInventoryUpdate() {
    // 0x100EBD30 (the game flags' bit 6 clear)
    Hud* hudDisplay = gameHud();
    PlayerManager* playerManager = actor_.manager();
    if (!hudDisplay || !playerManager) return;
    if (!(playerManager->hudFlags() & kHudFlagBlankInventory)) return;

    hudDisplay->weaponDisplay(0);
    hudDisplay->dpadInventoryDisplay(0, 0, 0, 0, 0, kBlankInventoryIcon, kBlankInventoryIcon, kBlankInventoryIcon,
                                     kBlankInventoryIcon);
    playerManager->hudFlagsSet(playerManager->hudFlags() & ~kHudFlagBlankInventory);
}

void PlayerController::subStateExit() {
    // 0x100EDAE0: the handle released (the behaviour keeps running)
    handle_.release();
}

void PlayerController::exploreExit() {
    // 0x100ED260: the actor's vt+0x78(1.0), the steering's acceleration scale (pup vt+0xBC)
    if (HumanPuppet* puppet = actor_.puppet()) puppet->accelScaleSet(1.0f);
}

bool PlayerController::stopped() const {
    // 0x100ED7E0: the speed (vt+0x6C), the yaw rate (pup vt+0xD0) and the pitch rate (+0x26C) at
    // most 1e-4
    const HumanPuppet* puppet = actor_.puppet();
    if (!(std::fabs(actor_.speed()) <= kStoppedRate)) return false;
    if (!(std::fabs(puppet ? puppet->yawSpeed() : 0.0f) <= kStoppedRate)) return false;

    return std::fabs(puppet ? puppet->pitchSpeed() : 0.0f) <= kStoppedRate;
}

void PlayerController::exploreUpdate(f32 dt) {
    // 0x100ED280. (0x100EEA80, the controller's own key bindings' callbacks, and the HUD's
    // 0x102DBCF0 aren't mirrored.)
    actor_.moveInput(dt, *in_);  // 0x100EEBC0 (the tick event's dt)

    // The U-turn, once per request when it may: behaviour 0x2F (resumable), the latch (+0x1AC)
    // kept until the request is gone (0x100ED280)
    if (actor_.uturnRequested()) {
        if (!uturnLatch_ && actor_.canDo(kBehaviourUTurn, false)) {
            BehaviourHandle uturnHandle;
            actor_.startResumable(uturnHandle, kBehaviourUTurn);
            uturnLatch_ = true;
        }
    } else {
        uturnLatch_ = false;
    }

    lookInput(actor_.runRequested(), actor_.blendedStick(), *in_);  // 0x100EFA70
    const bool run = !actor_.staminaLow() && actor_.runRequested() && actor_.canDo(kBehaviourRun, true);

    // No run while a reload (0x22) runs, unless the run action changed since the run last started
    // (+0x1F0, read before this frame's): then the run, forced, displaces the reload (equal
    // priorities, conflicting channels: its update aborted, the reload cancelled, docs/gameplay/
    // firearms.md 6.8). +0x1F0 set when the run action (page 0, mask 4) changed this frame (its
    // condition's vt+0x20: pressed or released)
    const bool noRun = actor_.isRunning(kBehaviourReload) && !runLatch_;
    if (const PlayerManager* manager = actor_.manager(); manager && manager->changed(action::Run)) runLatch_ = true;
    const bool crouched = actor_.isRunning(kBehaviourCrouched);

    // Deep water (0x10273F60 on the actor's puppet of kind 0, +0xBC vt+0x94(0)) and the aim wanted
    // (0x100DC4B0 on the playable actor, 0x100ED48F): either keeps a move a walk. (The aim was
    // taken as absent here, so a held run displaced the aim and, through its mask, a throw before
    // its release: docs/gameplay/throwables.md 8.)
    const Puppet* mainPuppet = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr;
    const bool deepWater = mainPuppet && mainPuppet->inDeepWater();
    const bool aiming = actor_.aimWanted();
    i32 event;

    if (actor_.inCrouchArea() && !crouched) {
        event = kEventCrouchIn;
    } else {
        const Gear::Vec3 velocity = actor_.moveVelocity();
        const bool moving = 1e-07f < std::fabs(velocity.x) || 1e-07f < std::fabs(velocity.y) ||
                            1e-07f < std::fabs(velocity.z) || 1e-07f < std::fabs(actor_.yawInput()) ||
                            1e-07f < std::fabs(actor_.pitchInput());

        if (moving) {
            event = (!noRun && run && !crouched && !deepWater && !aiming) ? kEventRun : kEventWalk;
        } else {
            event = kEventIdle;
        }
    }

    machine_.dispatch(event);

    // The stamina's refill, whenever it may (the run blocks it)
    if (actor_.canDo(kBehaviourStaminaRefill, false)) {
        BehaviourHandle refillHandle;
        actor_.startResumable(refillHandle, kBehaviourStaminaRefill);
    }

    // The pad's look copied for the actor (+0xC24; [I] +0xC18, the move stick's copy, isn't
    // mirrored: nothing reads it here). The explore's actions: the weapon's (0x100F1A90), then the
    // controller's move and turn factors emptied (+0x7C, +0x6C)
    actor_.rawLookSet(rawLook_);
    weaponControl(dt);
    actor_.modifiersClear();
}

void PlayerController::idleStoppedEnter(f32 dt) {
    // 0x100EE540: the explore's actions (0x100F1A90) then stand-still 0x1B started, without CanDo
    weaponControl(dt);
    BehaviourHandle standStillHandle;
    actor_.startResumable(standStillHandle, kBehaviourStandStill);
}

void PlayerController::walkState() {
    // 0x100EE020: the walk (re)started when there's none or it ended
    if (!handle_.null() && !handle_.ended()) return;
    if (actor_.canDo(kBehaviourWalk, true)) actor_.startResumable(handle_, kBehaviourWalk);
}

void PlayerController::runState() {
    // 0x100EE100: the run (re)started when there's none, or it ended other than done (a run that
    // ran out of stamina isn't restarted while the state holds)
    if (!handle_.null()) {
        if (!handle_.ended()) return;
        if (handle_.succeeded()) return;
    }

    if (actor_.canDo(kBehaviourRun, true)) {
        actor_.startResumable(handle_, kBehaviourRun);
        runLatch_ = false;
    }
}

void PlayerController::crouchInState() {
    // 0x100ED620: CrouchIn (0x100EB6A0) the same way
    if (!handle_.null()) {
        if (!handle_.ended()) return;
        if (handle_.succeeded()) return;
    }

    if (actor_.canDo(kBehaviourCrouchIn, true)) actor_.startResumable(handle_, kBehaviourCrouchIn);
}

void PlayerController::ladderEnter() {
    // 0x100EDA60: the handle on the actor's ladder behaviour (0x1025D940(0x44))
    handle_.assign(actor_.behaviours().first(kBehaviourLadder));
}

void PlayerController::ladderUpdate(f32) {
    // 0x100EDB40. (0x100EEA80, the controller's own key bindings' callbacks, isn't mirrored; the
    // input map's user flag +0x33A8 bit 14 and the profile, +0x2C58: [I] enabled, profile 0.)
    // The move stick (the input map's +0x6C, flag 0x10000; × the calibration curve, FUN_100E3290:
    // 1 without one), each axis under 0.2 dropped: PA +0xC74
    Gear::Vec3 moveStick = in_->stick;
    if (std::fabs(moveStick.x) < kLadderStickDeadZone) moveStick.x = 0.0f;
    if (std::fabs(moveStick.y) < kLadderStickDeadZone) moveStick.y = 0.0f;

    // The look stick (+0x70; × its curve, 0x100E33B0; under 0.2: 0.2·(5·v)³). The
    // mouse (FUN_10196E70) accumulates an offset, ±1 at most, 1/6000 a count (0x1032AF54)
    Gear::Vec3 lookStick{in_->padLook.x, in_->padLook.y, 0.0f};
    for (f32* axis : {&lookStick.x, &lookStick.y}) {
        if (std::fabs(*axis) < kLadderStickDeadZone) {
            const f32 scaled = *axis * kLadderLookCurveScale;
            *axis = scaled * scaled * scaled * kLadderLookCurveGain;
        }
    }

    auto clampUnit = [](f32 value) {
        if (value < -1.0f) return -1.0f;
        if (1.0f < value) return 1.0f;

        return value;
    };

    look_.x = clampUnit(look_.x + in_->mouse.x / kLadderMouseCountsPerUnit);
    look_.y = clampUnit(look_.y + in_->mouse.y / kLadderMouseCountsPerUnit);
    lookStick.x = lookStick.x + look_.x;
    lookStick.y = lookStick.y + look_.y;

    const f32 lookLength = std::sqrt(lookStick.x * lookStick.x + lookStick.y * lookStick.y + lookStick.z * lookStick.z);
    if (1.0f < lookLength) lookStick = {lookStick.x / lookLength, lookStick.y / lookLength, lookStick.z / lookLength};

    // Up or down: down while the ladder's behaviour plays a downward action (0x100F6840: 313, 314,
    // 317 to 323); the view tweaks' ladder curves of that way (0x100F4220 / 0x100F42D0: the
    // profile's, else profile 0's, else 0)
    bool down = false;
    if (handle_.record() && handle_.record()->behaviour && handle_.record()->behaviour->id() == kBehaviourLadder) {
        if (const HumanPuppet* puppet = actor_.puppet()) {
            const i32 action = puppet->actions().action();  // the index table 0x100F6890 over 313..323
            down = action == kLadderDownStepFirst || action == kLadderDownStepSecond ||
                   (kLadderDownRangeFirst <= action && action <= kLadderDownRangeLast);
        }
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MathCurve* horizontalCurve = actor_.ladderCurve(down, false);
    MathCurve* verticalCurve = actor_.ladderCurve(down, true);
    const Gear::Vec3 look{horizontalCurve ? ai.MTH_FloatCurve(horizontalCurve, lookStick.x) : 0.0f,
                          verticalCurve ? ai.MTH_FloatCurve(verticalCurve, lookStick.y) : 0.0f, lookStick.z};

    actor_.ladderInputSet(moveStick, look);  // +0xC74, +0xC80
}

void PlayerController::lockedUpdate(f32 dt) {
    // 0x100EE2B0: while the puppet follows a command (0x10272BF0), the move and the look input as
    // in the explore; else only the pad's raw input (+0x174 / +0x180), the actor's left as they were
    HumanPuppet* puppet = actor_.puppet();
    if (puppet && puppet->hasCommand()) {
        actor_.moveInput(dt, *in_);
        lookInput(actor_.runRequested(), actor_.blendedStick(), *in_);
    }

    actor_.rawLookSet(rawLook_);  // +0xC24 (0x100EE523)
}

}  // namespace Rabbids
