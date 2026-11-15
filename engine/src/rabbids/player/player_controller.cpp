#include "rabbids/player/player_controller.h"

#include <cmath>

#include "rabbids/managers/game_manager.h"
#include "rabbids/hud/hud.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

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
}  // namespace

zd_PlayerController::zd_PlayerController(PlayableActor& actor) : actor_(actor) {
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
    auto ladder = [this] { return actor_.isRunning(0x44); };  // 0x100ED970

    // 0x100ED8C0 / 0x100ED890: neither the walk nor the U-turn may start (forced): a behaviour of
    // priority 4 or more (5 for the U-turn) is pending or running
    auto locomotion = [this] { return actor_.canDo(0x18, true) || actor_.canDo(0x2F, true); };
    constexpr i32 kTick = zd_StateMachine::kTick;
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
    machine_.transitionAdd(kExplore, kForcedMove, kTick, [this] { return actor_.zd_ForcedMovePending(); });
    machine_.transitionAdd(kForcedMove, kExplore, kTick,
                           [this] { return !actor_.zd_ForcedMovePending() && !actor_.isRunning(0x19); });

    // 0x100ED9B0: start the fatal-fall fallback only when its behavior may run.
    machine_.transitionAdd(kExplore, kFall, kTick, [this] { return actor_.fatalFall() && actor_.canDo(0x29, false); });

    // 0x100ED790: return once behavior 0x29 is no longer running.
    machine_.transitionAdd(kFall, kExplore, kTick, [this] { return !actor_.isRunning(0x29); });

    // 0x10014660: started (leaf 6, the first child of the root)
    machine_.start();
}

void zd_PlayerController::fallEnter() {
    // 0x100ED710: record the life now, without posting the normal death-screen event.
    if (zd_GameFlow* flow = zd_GameFlow::instance()) flow->deathBookkeeping(2, false);
    zd_BehaviourHandle handle;
    actor_.startResumable(handle, 0x29);
}

void zd_PlayerController::forcedMoveUpdate() {
    // 0x100EE240: local handles are released after the resumable start.
    const bool pending = actor_.zd_ForcedMovePending();
    if (pending ? !actor_.canDo(0x19, false) : !actor_.isRunning(0x19)) return;
    zd_BehaviourHandle handle;
    actor_.startResumable(handle, pending ? 0x19 : 0x1A);
}

void zd_PlayerController::update(f32 dt, const ControlInput& in) {
    // 0x100F4380: the keyboard input's (DAT_1035C184) recentring first (0x10004500)
    if (const PlayerManager* pm = PlayerManager::instance()) pm->zd_MouseRecentre();
    in_ = &in;
    machine_.tick(dt);  // 0x10014800
    dpadInventoryUpdate();
}

void zd_PlayerController::dpadInventoryUpdate() {
    // 0x100EBD30 (the game flags' bit 6 clear)
    zd_Hud* hud = zd_GameHud();
    PlayerManager* pm = actor_.manager();
    if (!hud || !pm) return;
    if (!(pm->hudFlags() & 4)) return;
    hud->weaponDisplay(0);
    hud->dpadInventoryDisplay(0, 0, 0, 0, 0, 5, 5, 5, 5);
    pm->hudFlagsSet(pm->hudFlags() & ~4u);
}

void zd_PlayerController::subStateExit() {
    // 0x100EDAE0: the handle released (the behaviour keeps running)
    handle_.release();
}

void zd_PlayerController::exploreExit() {
    // 0x100ED260: the actor's vt+0x78(1.0), the steering's acceleration scale (pup vt+0xBC)
    if (HumanPuppet* p = actor_.puppet()) p->accelScaleSet(1.0f);
}

bool zd_PlayerController::stopped() const {
    // 0x100ED7E0: the speed (vt+0x6C), the yaw rate (pup vt+0xD0) and the pitch rate (+0x26C) at
    // most 1e-4
    const HumanPuppet* p = actor_.puppet();
    if (!(std::fabs(actor_.speed()) <= 0.0001f)) return false;
    if (!(std::fabs(p ? p->yawSpeed() : 0.0f) <= 0.0001f)) return false;

    return std::fabs(p ? p->pitchSpeed() : 0.0f) <= 0.0001f;
}

void zd_PlayerController::exploreUpdate(f32 dt) {
    // 0x100ED280. (0x100EEA80, the controller's own key bindings' callbacks, and the HUD's
    // 0x102DBCF0 aren't mirrored.)
    actor_.moveInput(dt, *in_);  // 0x100EEBC0 (the tick event's dt)

    // The U-turn, once per request when it may: behaviour 0x2F (resumable), the latch (+0x1AC)
    // kept until the request is gone (0x100ED280)
    if (actor_.uturnRequested()) {
        if (!uturnLatch_ && actor_.canDo(0x2F, false)) {
            zd_BehaviourHandle h;
            actor_.startResumable(h, 0x2F);
            uturnLatch_ = true;
        }
    } else {
        uturnLatch_ = false;
    }

    lookInput(actor_.runRequested(), actor_.blendedStick(), *in_);  // 0x100EFA70
    const bool run = !actor_.staminaLow() && actor_.runRequested() && actor_.canDo(0x2D, true);

    // No run while a reload (0x22) runs, unless the run action changed since the run last started
    // (+0x1F0, read before this frame's): then the run, forced, displaces the reload (equal
    // priorities, conflicting channels: its update aborted, the reload cancelled, docs/gameplay/
    // firearms.md 6.8). +0x1F0 set when the run action (page 0, mask 4) changed this frame (its
    // condition's vt+0x20: pressed or released)
    const bool noRun = actor_.isRunning(0x22) && !runLatch_;
    if (const PlayerManager* m = actor_.manager(); m && m->changed(action::Run)) runLatch_ = true;
    const bool crouched = actor_.isRunning(0x46);

    // Deep water (0x10273F60 on the actor's puppet of kind 0, +0xBC vt+0x94(0)) and the aim wanted
    // (0x100DC4B0 on the playable actor, 0x100ED48F): either keeps a move a walk. (The aim was
    // taken as absent here, so a held run displaced the aim and, through its mask, a throw before
    // its release: docs/gameplay/throwables.md 8.)
    const Puppet* main = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr;
    const bool deepWater = main && main->zd_InDeepWater();
    const bool aiming = actor_.aimWanted();
    i32 ev;

    if (actor_.inCrouchArea() && !crouched) {
        ev = kEventCrouchIn;
    } else {
        const core::Vec3 v = actor_.moveVelocity();
        const bool moving = 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z) ||
                            1e-07f < std::fabs(actor_.yawInput()) || 1e-07f < std::fabs(actor_.pitchInput());

        if (moving)
            ev = (!noRun && run && !crouched && !deepWater && !aiming) ? kEventRun : kEventWalk;
        else
            ev = kEventIdle;
    }

    machine_.dispatch(ev);

    // The stamina's refill, whenever it may (the run blocks it)
    if (actor_.canDo(0x3C, false)) {
        zd_BehaviourHandle h;
        actor_.startResumable(h, 0x3C);
    }

    // The pad's look copied for the actor (+0xC24; [I] +0xC18, the move stick's copy, isn't
    // mirrored: nothing reads it here). The explore's actions: the weapon's (0x100F1A90), then the
    // controller's move and turn factors emptied (+0x7C, +0x6C)
    actor_.rawLookSet(rawLook_);
    weaponControl(dt);
    actor_.modifiersClear();
}

void zd_PlayerController::idleStoppedEnter(f32 dt) {
    // 0x100EE540: the explore's actions (0x100F1A90) then stand-still 0x1B started, without CanDo
    weaponControl(dt);
    zd_BehaviourHandle h;
    actor_.startResumable(h, 0x1B);
}

void zd_PlayerController::walkState() {
    // 0x100EE020: the walk (re)started when there's none or it ended
    if (!handle_.null() && !handle_.ended()) return;
    if (actor_.canDo(0x18, true)) actor_.startResumable(handle_, 0x18);
}

void zd_PlayerController::runState() {
    // 0x100EE100: the run (re)started when there's none, or it ended other than done (a run that
    // ran out of stamina isn't restarted while the state holds)
    if (!handle_.null()) {
        if (!handle_.ended()) return;
        if (handle_.succeeded()) return;
    }

    if (actor_.canDo(0x2D, true)) {
        actor_.startResumable(handle_, 0x2D);
        runLatch_ = false;
    }
}

void zd_PlayerController::crouchInState() {
    // 0x100ED620: CrouchIn (0x100EB6A0) the same way
    if (!handle_.null()) {
        if (!handle_.ended()) return;
        if (handle_.succeeded()) return;
    }

    if (actor_.canDo(0x45, true)) actor_.startResumable(handle_, 0x45);
}

void zd_PlayerController::ladderEnter() {
    // 0x100EDA60: the handle on the actor's ladder behaviour (0x1025D940(0x44))
    handle_.assign(actor_.behaviours().first(0x44));
}

void zd_PlayerController::ladderUpdate(f32) {
    // 0x100EDB40. (0x100EEA80, the controller's own key bindings' callbacks, isn't mirrored; the
    // input map's user flag +0x33A8 bit 14 and the profile, +0x2C58: [I] enabled, profile 0.)
    // The move stick (the input map's +0x6C, flag 0x10000; × the calibration curve, FUN_100E3290:
    // 1 without one), each axis under 0.2 dropped: PA +0xC74
    core::Vec3 mv = in_->stick;
    if (std::fabs(mv.x) < 0.2f) mv.x = 0.0f;
    if (std::fabs(mv.y) < 0.2f) mv.y = 0.0f;

    // The look stick (+0x70; × its curve, 0x100E33B0; under 0.2: 0.2·(5·v)³). The
    // mouse (FUN_10196E70) accumulates an offset, ±1 at most, 1/6000 a count (0x1032AF54)
    core::Vec3 lk{in_->padLook.x, in_->padLook.y, 0.0f};
    for (f32* c : {&lk.x, &lk.y})
        if (std::fabs(*c) < 0.2f) {
            const f32 t = *c * 5.0f;
            *c = t * t * t * 0.2f;
        }
    auto clamp1 = [](f32 v) { return v < -1.0f ? -1.0f : (1.0f < v ? 1.0f : v); };
    look_.x = clamp1(look_.x + in_->mouse.x / 6000.0f);
    look_.y = clamp1(look_.y + in_->mouse.y / 6000.0f);
    lk.x = lk.x + look_.x;
    lk.y = lk.y + look_.y;
    const f32 l = std::sqrt(lk.x * lk.x + lk.y * lk.y + lk.z * lk.z);
    if (1.0f < l) lk = {lk.x / l, lk.y / l, lk.z / l};

    // Up or down: down while the ladder's behaviour plays a downward action (0x100F6840: 313, 314,
    // 317 to 323); the view tweaks' ladder curves of that way (0x100F4220 / 0x100F42D0: the
    // profile's, else profile 0's, else 0)
    bool down = false;
    if (handle_.record() && handle_.record()->behaviour && handle_.record()->behaviour->id() == 0x44)
        if (const HumanPuppet* p = actor_.puppet()) {
            const i32 a = p->actions().action();  // the index table 0x100F6890 over 313..323
            down = a == 313 || a == 314 || (317 <= a && a <= 323);
        }
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_MTH_tt_Curve* hor = actor_.ladderCurve(down, false);
    zd_MTH_tt_Curve* ver = actor_.ladderCurve(down, true);
    const core::Vec3 look{hor ? ai.MTH_FloatCurve(hor, lk.x) : 0.0f, ver ? ai.MTH_FloatCurve(ver, lk.y) : 0.0f, lk.z};

    actor_.ladderInputSet(mv, look);  // +0xC74, +0xC80
}

void zd_PlayerController::lockedUpdate(f32 dt) {
    // 0x100EE2B0: while the puppet follows a command (0x10272BF0), the move and the look input as
    // in the explore; else only the pad's raw input (+0x174 / +0x180), the actor's left as they were
    HumanPuppet* p = actor_.puppet();
    if (p && p->hasCommand()) {
        actor_.moveInput(dt, *in_);
        lookInput(actor_.runRequested(), actor_.blendedStick(), *in_);
    }

    actor_.rawLookSet(rawLook_);  // +0xC24 (0x100EE523)
}

}  // namespace rabbids
