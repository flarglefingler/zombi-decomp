#include "Rabbids/Bunnies/BunnyController/BunnyController.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.h"
#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

// The zombie's brain, rabbids::BunnyActor's default controller (m_WhichController 0; constructor 0x100AFAD0): its
// construction, its tick (0x100B2E20), the machine it builds (init 0x100B0D40, 27 states) and the helpers the states
// share, then the parts of the states that belong to the special zombies and to the player's finishing blow:
//   state 8   frozen for the finishing blow (behaviour 0x59, 0x100B7BA0; the actor's delegates 0x10096320 / 0x100990E0)
//   state 0x1E  the screamer's scream (behaviour 0x5A, 0x100B87C0) and the scream's waking of sleepers (0x100963E0)
//   state 0x1D  the spitter's spit (behaviour 0x55, 0x100B8A30) and the engage state's spit branch (0x100B38FC)
//   state 9   the stuck zombie's, which lies where it is and plays its map's generics (0x100B8D70, 0x100B6080)
//   state 0x1C  the radar jammer's teleport (behaviour 0x50, 0x100B7DD0) and the re-attack after it (0x100B4590)
// The other states are in Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp.
// Was: bunny_controller.cpp, bunny_controller_finish_him.cpp, bunny_controller_scream.cpp, bunny_controller_spit.cpp,
// bunny_controller_stuck.cpp, bunny_controller_teleport.cpp (wave 4.2).
// Specified by docs/gameplay/zombies.md 4, docs/gameplay/zombie_types.md 5.2, 8.2, 9.2, 9.3, 10 and
// docs/gameplay/melee.md 6 (the finishing blow).

namespace Rabbids {

namespace {

// The machine's states, as built by 0x100B0D40 (docs/gameplay/zombies.md 4.2); the states' own code is
// BunnyControllerStates.cpp. Ours: the names (the ids are the DLL's [V]).
constexpr i32 kNoParent = -1;
constexpr i32 kStateRoot = 4;
constexpr i32 kStateInterrupted = 0x12;  // the start, and after an aborted behaviour
constexpr i32 kStateIdle = 7;
constexpr i32 kStateFinishHim = 8;  // frozen for the player's finishing blow
constexpr i32 kStateStuck = 9;
constexpr i32 kStateActive = 0x11;  // the superstate of the awake zombie's states
constexpr i32 kStateHub = 0x19;     // "decide": the active state's default child
constexpr i32 kStateJammerTeleport = 0x1C;
constexpr i32 kStateScream = 0x1E;
constexpr i32 kStatePhase = 0xA;  // the scripted phases
constexpr i32 kStateGoTo = 6;     // roaming or investigating a point
constexpr i32 kStateEngage = 5;   // the chase and the attack decision
constexpr i32 kStateBackOff = 0xC;
constexpr i32 kStateReact = 0xE;  // reacts to a sight or a sound
constexpr i32 kStateSmell = 0xD;  // reacts to a smell
constexpr i32 kStateSleeperWake = 0xF;
constexpr i32 kStateNotUpright = 0x10;
constexpr i32 kStateEmpty = 0xB;  // empty: the engage state is entered again through it
constexpr i32 kStatePrepareGrab = 0x13;
constexpr i32 kStateGrab = 0x14;
constexpr i32 kStateSpit = 0x1D;
constexpr i32 kStatePreparePunch = 0x1A;
constexpr i32 kStatePunch = 0x1B;
constexpr i32 kStateEat = 0x1F;  // unreachable: the cut "eat the dead target" (docs/gameplay/zombies.md 4.8)
constexpr i32 kStateWolfTrap = 0x15;
constexpr i32 kStateWolfTrapFirst = 0x16;
constexpr i32 kStateWolfTrapSecond = 0x17;
constexpr i32 kStateWolfTrapLast = 0x18;

// The events the transitions listen to (0x100B0D40's transitions: from, to, event). Ours: the names.
constexpr i32 kEventEngage = 6;             // active -> engage
constexpr i32 kEventToEmptyState = 0xC;     // active -> the empty state (engage is entered again with kEventEngage)
constexpr i32 kEventHub = 0x19;             // active -> the hub
constexpr i32 kEventTeleport = 0x1D;        // root -> the jammer's teleport
constexpr i32 kEventScream = 0x20;          // root -> the screamer's scream
constexpr i32 kEventPrepareGrab = 0x14;     // engage, or the punch -> prepare grab
constexpr i32 kEventGrab = 0x15;            // prepare grab -> grab (its action starts the grab-bite)
constexpr i32 kEventGrabCrouchArea = 0x1E;  // engage -> grab, the crouch-area grab (behaviour 0x52)
constexpr i32 kEventGrabLadderTop = 0x21;   // engage -> grab, the ladder grabs (behaviour 0x5C)
constexpr i32 kEventGrabLadderBottom = 0x22;
constexpr i32 kEventGrabLadderMiddle = 0x23;
constexpr i32 kEventSpit = 0x1F;           // engage -> the spit
constexpr i32 kEventEat = 0x24;            // active -> the unreachable eating state: never dispatched
constexpr i32 kEventPreparePunch = 0x1A;   // engage -> prepare punch
constexpr i32 kEventPunchConnects = 0x1B;  // prepare punch -> punch
constexpr i32 kEventPunchMisses = 0x1C;
constexpr i32 kEventStuck = 0xA;         // root -> the stuck zombie's state
constexpr i32 kEventFinishHim = 9;       // root -> frozen for the finishing blow
constexpr i32 kEventIdle = 8;            // root -> idle
constexpr i32 kEventInterrupted = 0x13;  // root -> interrupted
constexpr i32 kEventActivate = 0x12;     // root -> active
constexpr i32 kEventBackOff = 0xD;       // engage -> back off
constexpr i32 kEventSmell = 0xE;         // the hub -> the smell reaction
constexpr i32 kEventReact = 0xF;         // the hub -> the sight / sound reaction
constexpr i32 kEventSleeperWake = 0x10;
constexpr i32 kEventNotUpright = 0x11;
constexpr i32 kEventWolfTrap = 0x16;  // the hub -> the wolf trap
constexpr i32 kEventGoTo = 7;         // the hub -> go to a point
constexpr i32 kEventPhase = 0xB;      // the hub -> the scripted phases
constexpr i32 kEventWolfTrapNext = 0x17;
constexpr i32 kEventWolfTrapEnd = 0x18;

// A tick's distance to a target when there is none (0x100B2E20): the compiler's FLT_MAX-like literal, kept as it is
constexpr f32 kNoTargetDistance = 3.402822e+38f;

// The stay command's arrival tolerance (0x1025A460, m)
constexpr f32 kStayTolerance = 0.0001f;

// The puppet's category "lying" (the sleeper's wake-up, 0x100963E0)
constexpr i32 kPuppetCategoryLying = 6;

// The spitter's aggressive wait: the generic action behaviour 0 plays while it stares (0x100AFA10 -> 0x10263860)
constexpr i32 kAggressiveWaitGenericAction = 0x2000003;

// The detector's stimulus types (the bits of the perceived type; docs/gameplay/zombies.md 5.7, InterestManager.cpp)
constexpr u32 kStimulusSmell = 0x1;
constexpr u32 kStimulusTorch = 0x2;
constexpr u32 kStimulusAudition = 0x10;
constexpr u32 kStimulusVision = 0x100;
constexpr u32 kStimulusInterestPoint = 0x1000;
constexpr u32 kStimulusLastKnownPosition = 0x2000;

// The stuck zombie's (state 9, docs/gameplay/zombie_types.md 10): the stimuli that wake it (0x3113: the zombie's
// whole perception capacity), the generic actions it plays, its steps (+0x168), the distances of its steps (m) and
// the cricket bat's inventory item that wakes the fake former survivor
constexpr u32 kStuckWakeStimuli = kStimulusVision | kStimulusInterestPoint | kStimulusLastKnownPosition |
                                  kStimulusAudition | kStimulusTorch | kStimulusSmell;
constexpr i32 kStuckGenericLyingStill = 8;
constexpr i32 kStuckGenericWaking = 9;
constexpr i32 kStuckGenericWaiting = 10;
constexpr i32 kStuckGenericAggressive = 11;
constexpr u32 kStuckStepLying = 0;
constexpr u32 kStuckStepWaking = 1;
constexpr u32 kStuckStepWaiting = 2;
constexpr u32 kStuckStepAggressive = 3;
constexpr f32 kStuckAggressiveRange = 6.0f;
constexpr f32 kStuckWaitRange = 8.0f;
constexpr i32 kCricketBatItem = 6;

// The jammer's re-attack voice: the puppet's sound item 0x3A (Zmb_Nrs_N1_Sfx_Teleport_Appear_Attack)
constexpr i32 kReappearAttackVoiceItem = 0x3A;

}  // namespace

// The controller's construction, its tick and its helpers; its states are
// Rabbids/Bunnies/BunnyController/BunnyControllerStates.cpp.
BunnyController::BunnyController(BunnyActor& actor) : actor_(actor) {
    // 0x100AFAD0: the machine (0x100134A0), the fields cleared, +0x15C and +0x16C −1
}

BunnyController::~BunnyController() { machine_.reset(); }

void BunnyController::init() {
    // 0x100B0D40
    home_ = actor_.object->posGet();  // +0x4C
    handle_.release();                // +0x58: the null record
    phase_ = 0;                       // +0x144
    reappear_ = -1.0f;                // +0x15C
    targetSet(nullptr);               // +0x5C
    commandStay();

    // The states (0x10013CF0 the root, 0x10013D80 each: id, parent, enter, exit, update), in the
    // DLL's order: a parent's first child is its default
    StateMachine& machine = machine_;
    machine.stateAdd(kStateRoot, kNoParent);
    machine.stateAdd(kStateInterrupted, kStateRoot, [this](f32) { interruptedEnter(); });
    machine.stateAdd(kStateIdle, kStateRoot, [this](f32) { idleEnter(); }, {}, [this](f32 dt) { idleUpdate(dt); });
    machine.stateAdd(kStateFinishHim, kStateRoot,
                     [this](f32) { finishHimEnter(); });  // the finish-him freeze (beh 0x59)
    machine.stateAdd(
        kStateStuck, kStateRoot, [this](f32) { stuckEnter(); }, [this](f32) { stuckExit(); },
        [this](f32) { stuckUpdate(); });  // the stuck zombie's
    machine.stateAdd(
        kStateActive, kStateRoot, [this](f32) { activeEnterExit(); }, [this](f32) { activeEnterExit(); },
        [this](f32 dt) { activeUpdate(dt); });
    machine.stateAdd(kStateHub, kStateActive, {}, {}, [this](f32) { hubUpdate(); });

    // the jammer's teleport (beh 0x50)
    machine.stateAdd(
        kStateJammerTeleport, kStateActive, [this](f32) { teleportEnter(); }, {}, [this](f32) { teleportUpdate(); });
    machine.stateAdd(
        kStateScream, kStateActive, [this](f32) { screamEnter(); }, [this](f32) { screamExit(); },
        [this](f32) { screamUpdate(); });  // the screamer's scream (beh 0x5A)
    machine.stateAdd(
        kStatePhase, kStateActive, [this](f32) { phaseEnter(); }, [this](f32) { phaseExit(); },
        [this](f32) { phaseUpdate(); });
    machine.stateAdd(
        kStateGoTo, kStateActive, [this](f32) { goToEnter(); }, [this](f32) { goToExit(); },
        [this](f32) { goToUpdate(); });

    // (exit vt+0x20: nothing)
    machine.stateAdd(kStateEngage, kStateActive, [this](f32) { engageEnter(); }, {}, [this](f32) { engageUpdate(); });
    machine.stateAdd(
        kStateBackOff, kStateActive, [this](f32) { backOffEnter(); },
        [this](f32) { actor_.alwaysLookingAtTargetSet(true); }, [this](f32) { backOffUpdate(); });  // (exit 0x100B6890)
    machine.stateAdd(kStateReact, kStateActive, [this](f32) { reactEnter(); }, {}, [this](f32) { reactUpdate(); });
    machine.stateAdd(kStateSmell, kStateActive, [this](f32) { smellEnter(); }, {}, [this](f32) { smellUpdate(); });
    machine.stateAdd(
        kStateSleeperWake, kStateActive, [this](f32) { sleeperEnter(); }, {}, [this](f32) { sleeperUpdate(); });
    machine.stateAdd(
        kStateNotUpright, kStateActive, [this](f32) { notUprightEnter(); }, {}, [this](f32) { notUprightUpdate(); });
    machine.stateAdd(kStateEmpty, kStateActive);
    machine.stateAdd(
        kStatePrepareGrab, kStateActive, [this](f32) { prepareGrabEnter(); }, {}, [this](f32) { prepareGrabUpdate(); });
    machine.stateAdd(
        kStateGrab, kStateActive, [this](f32) { grabEnter(); }, [this](f32) { grabExit(); },
        [this](f32) { grabUpdate(); });

    machine.stateAdd(
        kStateSpit, kStateActive, [this](f32) { spitEnter(); }, {},
        [this](f32) { spitUpdate(); });  // the spit (beh 0x55)
    machine.stateAdd(
        kStatePreparePunch, kStateActive, [this](f32) { preparePunchEnter(); }, {},
        [this](f32) { preparePunchUpdate(); });
    machine.stateAdd(
        kStatePunch, kStateActive, [this](f32) { punchEnter(); }, [this](f32) { punchExit(); },
        [this](f32) { punchUpdate(); });
    machine.stateAdd(kStateEat, kStateActive);  // (unreachable: its event 0x24 is never dispatched)
    machine.stateAdd(kStateWolfTrap, kStateActive);  // the wolf trap
    machine.stateAdd(kStateWolfTrapFirst, kStateWolfTrap, [this](f32) { unmirroredEnter(kStateWolfTrapFirst); });
    machine.stateAdd(kStateWolfTrapSecond, kStateWolfTrap, [this](f32) { unmirroredEnter(kStateWolfTrapSecond); });
    machine.stateAdd(kStateWolfTrapLast, kStateWolfTrap);

    // The transitions (0x10013F00: from, to, event, no guard; the grabs' five have an action that
    // starts their behaviour, all mirrored: the grab-bite's (0x100B0510: 0x39) and the crouch-area and
    // ladder grabs' four (0x100B0640: 0x52; 0x100B0BB0, 0x100B07C0, 0x100B0A20: 0x5C); OT-1227)
    machine.transitionAdd(kStateActive, kStateEngage, kEventEngage);
    machine.transitionAdd(kStateActive, kStateEmpty, kEventToEmptyState);
    machine.transitionAdd(kStateActive, kStateHub, kEventHub);
    machine.transitionAdd(kStateRoot, kStateJammerTeleport, kEventTeleport);
    machine.transitionAdd(kStateRoot, kStateScream, kEventScream);
    machine.transitionAdd(kStateEngage, kStatePrepareGrab, kEventPrepareGrab);
    machine.transitionAdd(kStatePrepareGrab, kStateGrab, kEventGrab, {},
                          [this](f32) { grabStart(); });  // (action 0x100B0510: beh 0x39)
    machine.transitionAdd(kStateEngage, kStateGrab, kEventGrabCrouchArea, {},
                          [this](f32) { environmentGrabStart(kEventGrabCrouchArea); });  // 0x100B0640
    machine.transitionAdd(kStateEngage, kStateGrab, kEventGrabLadderTop, {},
                          [this](f32) { environmentGrabStart(kEventGrabLadderTop); });  // 0x100B0BB0
    machine.transitionAdd(kStateEngage, kStateGrab, kEventGrabLadderBottom, {},
                          [this](f32) { environmentGrabStart(kEventGrabLadderBottom); });  // 0x100B07C0
    machine.transitionAdd(kStateEngage, kStateGrab, kEventGrabLadderMiddle, {},
                          [this](f32) { environmentGrabStart(kEventGrabLadderMiddle); });  // 0x100B0A20
    machine.transitionAdd(kStateEngage, kStateSpit, kEventSpit);
    machine.transitionAdd(kStateActive, kStateEat, kEventEat);
    machine.transitionAdd(kStateEngage, kStatePreparePunch, kEventPreparePunch);
    machine.transitionAdd(kStatePreparePunch, kStatePunch, kEventPunchConnects);
    machine.transitionAdd(kStatePreparePunch, kStatePunch, kEventPunchMisses);
    machine.transitionAdd(kStatePunch, kStatePrepareGrab, kEventPrepareGrab);

    machine.transitionAdd(kStateRoot, kStateStuck, kEventStuck);
    machine.transitionAdd(kStateRoot, kStateFinishHim, kEventFinishHim);
    machine.transitionAdd(kStateRoot, kStateIdle, kEventIdle);
    machine.transitionAdd(kStateRoot, kStateInterrupted, kEventInterrupted);
    machine.transitionAdd(kStateRoot, kStateActive, kEventActivate);
    machine.transitionAdd(kStateEngage, kStateBackOff, kEventBackOff);
    machine.transitionAdd(kStateHub, kStateSmell, kEventSmell);
    machine.transitionAdd(kStateHub, kStateReact, kEventReact);
    machine.transitionAdd(kStateHub, kStateSleeperWake, kEventSleeperWake);
    machine.transitionAdd(kStateHub, kStateNotUpright, kEventNotUpright);
    machine.transitionAdd(kStateHub, kStateWolfTrap, kEventWolfTrap);
    machine.transitionAdd(kStateHub, kStateGoTo, kEventGoTo);
    machine.transitionAdd(kStateHub, kStatePhase, kEventPhase);
    machine.transitionAdd(kStateWolfTrapFirst, kStateWolfTrapSecond, kEventWolfTrapNext);
    machine.transitionAdd(kStateWolfTrap, kStateWolfTrapLast, kEventWolfTrapEnd);

    machine.start();  // 0x10014660: 4, then 0x12
    actor_.perceptionReset();  // 0x102584A0
    actor_.idleExtraSet(1.0f);  // +0xE54
    roamCentreReset_ = true;  // +0x155
}

void BunnyController::tick(f32 dt) {
    // 0x100B2E20
    if (!actor_.puppet() || !actor_.puppet()->object) return;

    actor_.jammerTeleportingSet(machine_.active(kStateJammerTeleport));  // A+0xCA8

    Entity* targetEntity = target(true);
    f32 dist = kNoTargetDistance;
    if (targetEntity) {
        const Gear::Vec3 actorPosition = actor_.object->posGet();
        const Gear::Vec3 targetPosition = targetEntity->object->posGet();
        const f32 x = targetPosition.x - actorPosition.x;
        const f32 y = targetPosition.y - actorPosition.y;
        const f32 z = targetPosition.z - actorPosition.z;

        dist = std::sqrt(y * y + x * x + z * z);
    }

    if (actor_.stuck()) {
        // A stuck zombie (A+0xE78): its detector on and, once (+0x159, state 9's), state 9 (0xA:
        // root -> 9); nothing else
        if (!stuckEntered_) {
            actor_.detectorRunSet(true);  // A+0x3CC
            machine_.dispatch(kEventStuck);
        }
    } else {
        tickDecide(dist);
    }

    actor_.rageRadiusSet(dist);  // 0x10098400
    machine_.tick(dt);  // 0x10014800
    time_ = time_ + dt;
}

void BunnyController::tickDecide(f32 dist) {
    // 0x100B2E20's part without +0xE78
    const bool active = machine_.active(kStateActive);

    // The detector runs next frame inside the active state, or idle once its first wait is over
    actor_.detectorRunSet(active || (idle_[0] == 0.0f && machine_.active(kStateIdle)));

    bool skip = false;
    if (!active) {
        if (!handle_.null() && !handle_.ended()) {
            skip = true;
        } else if (actor_.canDo(kBehaviourMoveAndPlay, true) && !machine_.active(kStateFinishHim)) {
            handle_.release();
            machine_.dispatch(kEventActivate);
        }
    } else if (!machine_.active(kStateFinishHim) && !machine_.active(kStateWolfTrap) &&
               !machine_.active(kStatePrepareGrab) && !machine_.active(kStateGrab) &&
               !machine_.active(kStatePreparePunch) && !machine_.active(kStatePunch) && !handle_.null() &&
               handle_.ended()) {
        // (+0x15A, the scripted move's latch: never set here)
        if (handle_.aborted()) {
            machine_.dispatch(kEventInterrupted);
        } else if (handle_.failed()) {
            actor_.idleExtraSet(1.0f);
            machine_.dispatch(kEventIdle);
        }
    }

    (void)skip;

    // A jammer sent away by the damage she took (0x100B2540) teleports (0x1D: root -> 0x1C)
    if (actor_.jammer() && actor_.jammerTeleportDue() && !machine_.active(kStateJammerTeleport)) {
        machine_.dispatch(kEventTeleport);
    }

    // A screamer ready to scream (0x100B29B0) with a target screams (0x20: root -> 0x1E)
    if (actor_.screamer() && actor_.screamDue(dist) && !machine_.active(kStateScream) && bestTarget(true, true)) {
        machine_.dispatch(kEventScream);
    }
}

void BunnyController::pointForget() {
    // 0x100B22E0
    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();
}

Entity* BunnyController::target(bool alive) const {
    // 0x100B0480
    Entity* entity = entityOfRef(target_);
    if (alive && entity) {
        if (Entity* playable = entity->playableGet(); playable && !static_cast<Actor*>(playable)->alive()) {
            return nullptr;
        }
    }

    return entity;
}

void BunnyController::targetSet(const Entity* entity) {
    // 0x1000B810: the object's reference (ref-counted in the DLL)
    target_ = entity ? g_AIFunctionTable->OBJ_ObjRefGet(entity->object) : nullptr;
}

void BunnyController::targetTake(Entity* entity, bool onlyIfAlive) {
    // 0x100B2CA0
    target_ = nullptr;
    if (!entity) return;

    if (onlyIfAlive) {
        if (const auto* targetActor = dynamic_cast<const Actor*>(entity->actorGet());
            targetActor && targetActor->health() <= 0.0f) {
            return;
        }
    }

    targetSet(entity);
}

Entity* BunnyController::bestTarget(bool playersOnly, bool playersFirst) const {
    return actor_.bestTarget(playersOnly, playersFirst);  // vt+0x28 (0x100B0350 -> 0x10258260)
}

bool BunnyController::fresh(u32 mask) const {
    // vt+0x24 (0x100B4500)
    if ((actor_.perceived() & mask) == 0) return false;

    Entity* best = bestTarget(true, true);
    Entity* current = target(true);
    if (best) return best != current;

    Gear::Vec3 perceivedPoint;
    if (!current && actor_.pointGet(&perceivedPoint)) {
        if (!pointValid_) return true;

        // 0x10050230
        return point_.x != perceivedPoint.x || point_.y != perceivedPoint.y || point_.z != perceivedPoint.z;
    }

    return false;
}

void BunnyController::start(std::unique_ptr<Behaviour> behaviour) {
    // 0x10253DA0 into a fresh handle, assigned to +0x58 (0x100942F0)
    BehaviourHandle started;
    actor_.startResumable(started, std::move(behaviour));
    handle_.assign(started.record());
}

void BunnyController::handleKill(bool clearResumable) {
    // 0x10097990, then 0x100942F0 with the null record
    handle_.kill(clearResumable);
    handle_.release();
}

void BunnyController::commandStay() {
    command_.reset();  // 0x10259F00
    command_.goToValue(actor_.object->posGet(), kStayTolerance, 0.0f);  // 0x1025A460
    command_.speed.factor2(1.0f);  // 0x1025A5B0
    command_.sight.type = 0;  // 0x1025A520
    command_.look.type = 0;
}

bool BunnyController::actorCrossing(bool both) const { return actor_.crossing(both); }  // 0x10255390

// The default controller's part in the player's finishing blow: the freeze (state 8) and its end.
// docs/gameplay/melee.md 6, docs/gameplay/zombies.md 4.
void BunnyController::finishHimFreeze() {
    // 0x10096320 (called by the actor's begin delegate 0x10098AD0 on its +0x2F0): the dispatch
    // follows whether or not the handle held a behaviour
    if (!handle_.null()) handleKill(true);
    machine_.dispatch(kEventFinishHim);
}

void BunnyController::finishHimRelease() {
    // 0x100990E0 (the end delegate 0x100991A0)
    if (!handle_.null()) handleKill(false);
    machine_.dispatch(kEventActivate);
}

void BunnyController::finishHimEnter() {
    // 0x100B7BA0: behaviour 0x59 (the table's, or the class 0x10324200 when the slot has no
    // factory) started resumable into the handle
    std::unique_ptr<Behaviour> behaviour = bunnyBehaviourTable().create(kBehaviourFinishHimFreeze);
    if (!behaviour) behaviour = std::make_unique<BehaviourFinishHimFreeze>();
    start(std::move(behaviour));
}

// BunnyController's screamer state (0x1E) and a sleeper's waking by his scream.
// docs/gameplay/zombie_types.md 9.2, 9.3.
namespace {
// The reference's entity when it's alive (an entity with no actor counts; vt+0xAC, +0x1B4)
Entity* living(OBJRef* ref) {
    Entity* entity = entityOfRef(ref);
    if (!entity) return nullptr;

    if (const auto* actor = dynamic_cast<const Actor*>(entity->actorGet()); actor && actor->health() <= 0.0f) {
        return nullptr;
    }

    return entity;
}
}  // namespace

void BunnyController::screamEnter() {
    // 0x100B87C0: his target kept while it lives, else his best target (vt+0x28(0, 1)) when it
    // lives; behaviour 0x5A (the table's, 0x1025D300, else 0x100ACF60) with it (vt+0x34), started
    // resumable into +0x58
    if (!living(target_)) {
        Entity* best = bestTarget(false, true);
        target_ = nullptr;
        if (best && living(g_AIFunctionTable->OBJ_ObjRefGet(best->object))) targetSet(best);
    }

    std::unique_ptr<Behaviour> fromTable = actor_.behaviourTable().create(kBehaviourScream);
    auto* scream = dynamic_cast<BehaviourScream*>(fromTable.get());
    if (!scream) {
        fromTable = std::make_unique<BehaviourScream>();
        scream = static_cast<BehaviourScream*>(fromTable.get());
    }

    scream->configure(target_);  // vt+0x34
    start(std::move(fromTable));  // 0x10253DA0, into +0x58
}

void BunnyController::screamExit() {
    // 0x100B68F0: every exit rearms his clock
    actor_.screamRearm();
}

void BunnyController::screamUpdate() {
    // 0x100B5820: once the scream's over, the handle let go and the hub (0x19)
    if (handle_.null() || !handle_.ended()) return;

    handle_.release();
    machine_.dispatch(kEventHub);
}

bool BunnyController::sleeperWake() {
    // 0x100963E0
    if (!machine_.active(kStatePhase)) return false;

    const Puppet* first = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!first || !first->category(kPuppetCategoryLying)) return false;

    machine_.dispatch(kEventHub);

    return true;
}

// The zombie's brain's spitter parts (Rabbids/Bunnies/BunnyController/BunnyController.h; docs/gameplay/
// zombie_types.md 5.2): the engage state's spit branch and state 0x1D.
bool BunnyController::engageSpit(Entity* targetEntity, f32 distance, bool crawling, bool hitOk) {
    // 0x100B38FC: a spitter not crawling, in range (0x10098FF0)
    if (crawling || !actor_.spitter() || !actor_.spitRange(distance)) return false;

    // Facing and looking at the target (0x1000CBA0, 0x1025A4E0 twice), submitted (0x1025B880)
    EntityCommand faceCommand;
    faceCommand.sight.entity(targetEntity);
    faceCommand.look.entity(targetEntity);
    actor_.commandSubmit(faceCommand);

    // A living player and the spit ready (0x10098DB0): state 0x1D (event 0x1F)
    if (hitOk && actor_.canSpit(targetEntity)) {
        machine_.dispatch(kEventSpit);
        return true;
    }

    // From m_Spitter_LongRangeSpitRadius on, the chase goes on; under it, it stays and stares:
    // behaviour 0 with the aggressive wait (0x100AFA10 -> 0x10263860(0x2000003, −1, the command,
    // 1, 0, 0)), resumable (0x10253DA0) into +0x58
    if (actor_.spitLongRange() <= distance) return true;
    if (actor_.isRunning(kBehaviourIdle)) return true;  // 0x1025DA10(0)
    if (!handle_.null()) handleKill(true);  // 0x10093A10, 0x10097990(.., 1), 0x100942F0(null)

    EntityCommand stareCommand;
    stareCommand.sight.entity(targetEntity);
    stareCommand.look.entity(targetEntity);

    std::unique_ptr<BehaviourGenericAction> behaviour;
    std::unique_ptr<Behaviour> fromTable = bunnyBehaviourTable().create(kBehaviourIdle);
    if (auto* genericAction = dynamic_cast<BehaviourGenericAction*>(fromTable.get())) {
        fromTable.release();
        behaviour.reset(genericAction);
    } else {
        behaviour = std::make_unique<BehaviourGenericAction>(kBehaviourIdle);
    }

    behaviour->configure(kAggressiveWaitGenericAction, -1, stareCommand, true, false, 0.0f);
    start(std::move(behaviour));
    return true;
}

void BunnyController::spitEnter() {
    // 0x100B8A30: the target (+0x5C's entity; none when its actor is dead), behaviour 0x55 (the
    // table's, 0x1025D300, else 0x100ADF10) configured with it (0x100AE6F0) and started resumable
    // into +0x58; the spit's clock rearmed
    Entity* targetEntity = entityOfRef(target_);
    if (targetEntity) {
        const auto* targetActor = dynamic_cast<const Actor*>(targetEntity->actorGet());  // vt+0xAC
        if (targetActor && targetActor->health() <= 0.0f) targetEntity = nullptr;
    }

    std::unique_ptr<Behaviour> fromTable = actor_.behaviourTable().create(kBehaviourSpit);
    auto* spit = dynamic_cast<BehaviourSpit*>(fromTable.get());
    if (!spit) {
        fromTable = std::make_unique<BehaviourSpit>();
        spit = static_cast<BehaviourSpit*>(fromTable.get());
    }

    spit->configure(targetEntity);
    start(std::move(fromTable));  // 0x10253DA0, 0x100942F0 into +0x58
    actor_.spitRearm();
}

void BunnyController::spitUpdate() {
    // 0x100B5EE0: the spit over, the hub (0x19) and the grab's cool-down flag (+0xE58) cleared
    if (!handle_.null() && handle_.ended()) {
        handle_.release();
        machine_.dispatch(kEventHub);
        actor_.grabCoolDownOverSet(false);
    }
}

// BunnyController's stuck zombie state (9): it lies where it is and plays its map's generics as
// a target comes and goes. docs/gameplay/zombie_types.md 10.
namespace {
// Behaviour 0 (0x100AFA10: the actor's table's (+0x324, 0x1025D300(0)), else 0x10263580) with the
// generic `generic` and the command, until the generic action ends (0x10263860(generic, −1, the
// command, 0, 1, 0))
std::unique_ptr<Behaviour> stuckGeneric(const BunnyActor& actor, i32 generic, const EntityCommand& command) {
    std::unique_ptr<BehaviourGenericAction> behaviour;
    std::unique_ptr<Behaviour> fromTable = actor.behaviourTable().create(kBehaviourIdle);
    if (auto* genericAction = dynamic_cast<BehaviourGenericAction*>(fromTable.get())) {
        fromTable.release();
        behaviour.reset(genericAction);
    } else {
        behaviour = std::make_unique<BehaviourGenericAction>(kBehaviourIdle);
    }

    behaviour->configure(generic, -1, command, false, true, 0.0f);
    return behaviour;
}
}  // namespace

// The old bunny_controller_stuck.cpp was not on the -ffp-contract=off list: its sums are fused, as the DLL's.
#pragma clang fp contract(on)
void BunnyController::stuckEnter() {
    // 0x100B8D70: entered (+0x159); a stay (the target's actor, vt+0xAC, is asked for and unused);
    // lying still (generic 8), started resumable into +0x58; step 0 (+0x168)
    stuckEntered_ = true;
    commandStay();
    start(stuckGeneric(actor_, kStuckGenericLyingStill, command_));
    stuckStep_ = kStuckStepLying;
}

void BunnyController::stuckExit() {
    // 0x100B6A50: the tick sends it back
    stuckEntered_ = false;
}

void BunnyController::stuckUpdate() {
    // 0x100B6080. distance: the distance to its target (+0x5C) while the target's actor (vt+0xAC) lives
    // (+0x1B4 > 0), −1 without one
    f32 distance = -1.0f;
    if (Entity* targetEntity = entityOfRef(target_)) {
        const auto* targetActor = dynamic_cast<const Actor*>(targetEntity->actorGet());
        if (!(targetActor && targetActor->health() <= 0.0f)) {
            const Gear::Vec3 zombiePosition = actor_.object->posGet();
            const Gear::Vec3 targetPosition = targetEntity->object->posGet();
            const f32 x = targetPosition.x - zombiePosition.x;
            const f32 y = targetPosition.y - zombiePosition.y;
            const f32 z = targetPosition.z - zombiePosition.z;

            distance = std::sqrt(x * x + y * y + z * z);
        }
    }

    // Each step's generic replaces the last: a stay, then behaviour 0, resumable into +0x58
    const auto playGeneric = [this](i32 generic, u32 step) {
        commandStay();
        start(stuckGeneric(actor_, generic, command_));
        stuckStep_ = step;
    };

    switch (stuckStep_) {
        case kStuckStepLying: {
            // 0x100B6080: the fake former survivor ignores detector stimuli. It wakes as soon as
            // DRC application 0xC's inventory reports any cricket bat (item 6) through 0x101F6E30.
            // Other stuck zombies instead wait for a fresh 0x3113 stimulus.
            bool wake = false;
            if (actor_.fakePlayerZombie()) {
                const DRCManager* drc = DRCManager::instance();  // 0x102AABF0(0xC)
                const AppInventory* inventory = drc ? drc->inventory() : nullptr;
                wake = inventory && inventory->countOf(kCricketBatItem) > 0;
            } else {
                wake = fresh(kStuckWakeStimuli);
            }

            if (wake) playGeneric(kStuckGenericWaking, kStuckStepWaking);
            break;
        }
        case kStuckStepWaking:
            // Once the wake has ended: its best target (vt+0x28(1, 1)) taken while it lives, waiting
            if (!handle_.null() && !handle_.ended()) return;

            commandStay();
            targetTake(bestTarget(true, true), true);
            start(stuckGeneric(actor_, kStuckGenericWaiting, command_));
            stuckStep_ = kStuckStepWaiting;

            break;
        case kStuckStepWaiting:
            // Aggressive within 6 m; with no target, lying still again
            if (0.0f <= distance && distance < kStuckAggressiveRange) {
                playGeneric(kStuckGenericAggressive, kStuckStepAggressive);
            } else if (distance < 0.0f) {
                playGeneric(kStuckGenericLyingStill, kStuckStepLying);
            }

            break;
        case kStuckStepAggressive:
            // Waiting again outside [0, 8] m
            if (!(0.0f <= distance && distance <= kStuckWaitRange)) {
                playGeneric(kStuckGenericWaiting, kStuckStepWaiting);
            }

            break;
        default:
            break;
    }
}

#pragma clang fp contract(off)
// BunnyController's radar jammer states: the teleport (0x1C) and the re-attack after it (state
// 0x11's update). docs/gameplay/zombie_types.md 8.2.
// living() (the reference's entity when it's alive; vt+0xAC, +0x1B4) is the one of the scream above.

void BunnyController::teleportEnter() {
    // 0x100B7DD0: her target kept while it lives, else her best target (vt+0x28(0, 1)) when it
    // lives; kept as the one she left (+0x160); the player's grabber and puncher slots given back
    // (0x100B2AC0(0), 0x100B2BB0(0)); her target and what she perceives forgotten (+0x5C,
    // 0x102589B0); the re-attack's clock off (+0x15C −1), her damage counter 0 (A+0xCBC); behaviour
    // 0x50 (the table's, 0x1025D300, else 0x100A5DC0) with the target, started into +0x58
    if (!living(target_)) {
        Entity* best = bestTarget(false, true);
        target_ = nullptr;
        if (best && living(g_AIFunctionTable->OBJ_ObjRefGet(best->object))) targetSet(best);
    }

    reappearTarget_ = target_;
    slotSet(true, false);
    slotSet(false, false);
    target_ = nullptr;
    actor_.perceptionForget();
    reappear_ = -1.0f;
    actor_.jammerDamageReset();

    std::unique_ptr<Behaviour> fromTable = actor_.behaviourTable().create(kBehaviourJammerTeleport);
    auto* teleport = dynamic_cast<BehaviourJammerTeleport*>(fromTable.get());
    if (!teleport) {
        fromTable = std::make_unique<BehaviourJammerTeleport>();
        teleport = static_cast<BehaviourJammerTeleport*>(fromTable.get());
    }

    teleport->configure(reappearTarget_);  // vt+0x34
    start(std::move(fromTable));  // 0x10253DA0, into +0x58
}

void BunnyController::teleportUpdate() {
    // 0x100B5430: once the teleport's over, the target and the perception forgotten again, the
    // re-attack's clock started (+0x15C = 0), the handle let go, the hub (0x19), +0xE58 cleared
    if (handle_.null() || !handle_.ended()) return;

    target_ = nullptr;
    actor_.perceptionForget();
    reappear_ = 0.0f;
    handle_.release();
    machine_.dispatch(kEventHub);
    actor_.grabCoolDownOverSet(false);
}

void BunnyController::reattackUpdate(f32 dt) {
    // 0x100B4590: with the clock on (+0x15C ≥ 0) and the target she left (+0x160): the clock runs;
    // past m_JammerTimeBeforeReAttaquing + its draw + m_JammerTimeBeforeReappearing + its draw,
    // without a target of her own (0x100B0480(1)): when the one she left lives, a one-shot torch
    // detection (+0x464) and her re-attack's voice (item 0x3A, Zmb_Nrs_N1_Sfx_Teleport_Appear_Attack);
    // then the hub (0x19). The clock off and the target let go either way
#pragma clang fp contract(off)
    if (reappear_ < 0.0f || !reappearTarget_) return;

    reappear_ = dt + reappear_;

    const f32 reappearAt = actor_.jammerReattackIn() + actor_.jammerReattackTime() + actor_.jammerReappearIn() +
                           actor_.jammerReappearTime();
    if (!(reappearAt < reappear_)) return;

    if (!target(true)) {
        if (living(reappearTarget_)) {
            actor_.forceTorchSet();
            if (Puppet* voicePuppet = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr) {  // vt+0x94(0)
                voicePuppet->playSoundAt(kReappearAttackVoiceItem, voicePuppet->wetSoundList(), voicePuppet->object, -1,
                                         -1, 0);
            }
        }

        machine_.dispatch(kEventHub);
    }

    reappear_ = -1.0f;
    reappearTarget_ = nullptr;
}

}  // namespace Rabbids
