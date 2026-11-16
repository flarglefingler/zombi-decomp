#include "Rabbids/Zombies/BunnyController/BunnyController.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"

// The controller's construction, its tick and its helpers; its states are
// Rabbids/Zombies/BunnyController/BunnyControllerStates.cpp.
namespace Rabbids {

BunnyController::BunnyController(BunnyActor& actor) : actor_(actor) {
    // 0x100AFAD0: the machine (0x100134A0), the fields cleared, +0x15C and +0x16C −1
}

BunnyController::~BunnyController() { machine_.reset(); }

void BunnyController::init() {
    // 0x100B0D40
    home_ = actor_.object->posGet();  // +0x4C
    handle_.release();                   // +0x58: the null record
    phase_ = 0;                          // +0x144
    reappear_ = -1.0f;                   // +0x15C
    targetSet(nullptr);                  // +0x5C
    commandStay();

    // The states (0x10013CF0 the root, 0x10013D80 each: id, parent, enter, exit, update), in the
    // DLL's order: a parent's first child is its default
    StateMachine& m = machine_;
    m.stateAdd(4, -1);
    m.stateAdd(0x12, 4, [this](f32) { interruptedEnter(); });
    m.stateAdd(7, 4, [this](f32) { idleEnter(); }, {}, [this](f32 dt) { idleUpdate(dt); });
    m.stateAdd(8, 4, [this](f32) { finishHimEnter(); });    // the finish-him freeze (beh 0x59)
    m.stateAdd(
        9, 4, [this](f32) { stuckEnter(); }, [this](f32) { stuckExit(); },
        [this](f32) { stuckUpdate(); });  // the stuck zombie's
    m.stateAdd(
        0x11, 4, [this](f32) { activeEnterExit(); }, [this](f32) { activeEnterExit(); },
        [this](f32 dt) { activeUpdate(dt); });
    m.stateAdd(0x19, 0x11, {}, {}, [this](f32) { hubUpdate(); });

    // the jammer's teleport (beh 0x50)
    m.stateAdd(0x1C, 0x11, [this](f32) { teleportEnter(); }, {}, [this](f32) { teleportUpdate(); });
    m.stateAdd(
        0x1E, 0x11, [this](f32) { screamEnter(); }, [this](f32) { screamExit(); },
        [this](f32) { screamUpdate(); });  // the screamer's scream (beh 0x5A)
    m.stateAdd(0xA, 0x11, [this](f32) { phaseEnter(); }, [this](f32) { phaseExit(); }, [this](f32) { phaseUpdate(); });
    m.stateAdd(6, 0x11, [this](f32) { goToEnter(); }, [this](f32) { goToExit(); }, [this](f32) { goToUpdate(); });

    // (exit vt+0x20: nothing)
    m.stateAdd(5, 0x11, [this](f32) { engageEnter(); }, {}, [this](f32) { engageUpdate(); });
    m.stateAdd(
        0xC, 0x11, [this](f32) { backOffEnter(); }, [this](f32) { actor_.alwaysLookingAtTargetSet(true); },
        [this](f32) { backOffUpdate(); });  // (exit 0x100B6890)
    m.stateAdd(0xE, 0x11, [this](f32) { reactEnter(); }, {}, [this](f32) { reactUpdate(); });
    m.stateAdd(0xD, 0x11, [this](f32) { smellEnter(); }, {}, [this](f32) { smellUpdate(); });
    m.stateAdd(0xF, 0x11, [this](f32) { sleeperEnter(); }, {}, [this](f32) { sleeperUpdate(); });
    m.stateAdd(0x10, 0x11, [this](f32) { notUprightEnter(); }, {}, [this](f32) { notUprightUpdate(); });
    m.stateAdd(0xB, 0x11);
    m.stateAdd(0x13, 0x11, [this](f32) { prepareGrabEnter(); }, {}, [this](f32) { prepareGrabUpdate(); });
    m.stateAdd(0x14, 0x11, [this](f32) { grabEnter(); }, [this](f32) { grabExit(); }, [this](f32) { grabUpdate(); });
    m.stateAdd(0x1D, 0x11, [this](f32) { spitEnter(); }, {}, [this](f32) { spitUpdate(); });  // the spit (beh 0x55)
    m.stateAdd(0x1A, 0x11, [this](f32) { preparePunchEnter(); }, {}, [this](f32) { preparePunchUpdate(); });
    m.stateAdd(0x1B, 0x11, [this](f32) { punchEnter(); }, [this](f32) { punchExit(); }, [this](f32) { punchUpdate(); });
    m.stateAdd(0x1F, 0x11);  // (unreachable: its event 0x24 is never dispatched)
    m.stateAdd(0x15, 0x11);  // the wolf trap
    m.stateAdd(0x16, 0x15, [this](f32) { unmirroredEnter(0x16); });
    m.stateAdd(0x17, 0x15, [this](f32) { unmirroredEnter(0x17); });
    m.stateAdd(0x18, 0x15);

    // The transitions (0x10013F00: from, to, event, no guard; the grabs' five have an action that
    // starts their behaviour, all mirrored: the grab-bite's (0x100B0510: 0x39) and the crouch-area and
    // ladder grabs' four (0x100B0640: 0x52; 0x100B0BB0, 0x100B07C0, 0x100B0A20: 0x5C); OT-1227)
    m.transitionAdd(0x11, 5, 6);
    m.transitionAdd(0x11, 0xB, 0xC);
    m.transitionAdd(0x11, 0x19, 0x19);
    m.transitionAdd(4, 0x1C, 0x1D);
    m.transitionAdd(4, 0x1E, 0x20);
    m.transitionAdd(5, 0x13, 0x14);
    m.transitionAdd(0x13, 0x14, 0x15, {}, [this](f32) { grabStart(); });  // (action 0x100B0510: beh 0x39)
    m.transitionAdd(5, 0x14, 0x1E, {}, [this](f32) { environmentGrabStart(0x1E); });  // 0x100B0640
    m.transitionAdd(5, 0x14, 0x21, {}, [this](f32) { environmentGrabStart(0x21); });  // 0x100B0BB0
    m.transitionAdd(5, 0x14, 0x22, {}, [this](f32) { environmentGrabStart(0x22); });  // 0x100B07C0
    m.transitionAdd(5, 0x14, 0x23, {}, [this](f32) { environmentGrabStart(0x23); });  // 0x100B0A20
    m.transitionAdd(5, 0x1D, 0x1F);
    m.transitionAdd(0x11, 0x1F, 0x24);
    m.transitionAdd(5, 0x1A, 0x1A);
    m.transitionAdd(0x1A, 0x1B, 0x1B);
    m.transitionAdd(0x1A, 0x1B, 0x1C);
    m.transitionAdd(0x1B, 0x13, 0x14);

    m.transitionAdd(4, 9, 0xA);
    m.transitionAdd(4, 8, 9);
    m.transitionAdd(4, 7, 8);
    m.transitionAdd(4, 0x12, 0x13);
    m.transitionAdd(4, 0x11, 0x12);
    m.transitionAdd(5, 0xC, 0xD);
    m.transitionAdd(0x19, 0xD, 0xE);
    m.transitionAdd(0x19, 0xE, 0xF);
    m.transitionAdd(0x19, 0xF, 0x10);
    m.transitionAdd(0x19, 0x10, 0x11);
    m.transitionAdd(0x19, 0x15, 0x16);
    m.transitionAdd(0x19, 6, 7);
    m.transitionAdd(0x19, 0xA, 0xB);
    m.transitionAdd(0x16, 0x17, 0x17);
    m.transitionAdd(0x15, 0x18, 0x18);
    m.start();                  // 0x10014660: 4, then 0x12
    actor_.perceptionReset();   // 0x102584A0
    actor_.idleExtraSet(1.0f);  // +0xE54
    roamCentreReset_ = true;    // +0x155
}

void BunnyController::tick(f32 dt) {
    // 0x100B2E20
    if (!actor_.puppet() || !actor_.puppet()->object) return;
    actor_.jammerTeleportingSet(machine_.active(0x1C));  // A+0xCA8
    Entity* t = target(true);
    f32 dist = 3.402822e+38f;
    if (t) {
        const Gear::Vec3 a = actor_.object->posGet(), b = t->object->posGet();
        const f32 x = b.x - a.x, y = b.y - a.y, z = b.z - a.z;
        dist = std::sqrt(y * y + x * x + z * z);
    }

    if (actor_.stuck()) {
        // A stuck zombie (A+0xE78): its detector on and, once (+0x159, state 9's), state 9 (0xA:
        // root -> 9); nothing else
        if (!stuckEntered_) {
            actor_.detectorRunSet(true);  // A+0x3CC
            machine_.dispatch(0xA);
        }
    } else {
        tickDecide(dist);
    }

    actor_.rageRadiusSet(dist);  // 0x10098400
    machine_.tick(dt);           // 0x10014800
    time_ = time_ + dt;
}

void BunnyController::tickDecide(f32 dist) {
    // 0x100B2E20's part without +0xE78
    const bool active = machine_.active(0x11);

    // The detector runs next frame inside the active state, or idle once its first wait is over
    actor_.detectorRunSet(active || (idle_[0] == 0.0f && machine_.active(7)));
    bool skip = false;
    if (!active) {
        if (!handle_.null() && !handle_.ended()) {
            skip = true;
        } else if (actor_.canDo(0x17, true) && !machine_.active(8)) {
            handle_.release();
            machine_.dispatch(0x12);
        }
    } else if (!machine_.active(8) && !machine_.active(0x15) && !machine_.active(0x13) && !machine_.active(0x14) &&
               !machine_.active(0x1A) && !machine_.active(0x1B) && !handle_.null() && handle_.ended()) {
        // (+0x15A, the scripted move's latch: never set here)
        if (handle_.aborted()) {
            machine_.dispatch(0x13);
        } else if (handle_.failed()) {
            actor_.idleExtraSet(1.0f);
            machine_.dispatch(8);
        }
    }

    (void)skip;

    // A jammer sent away by the damage she took (0x100B2540) teleports (0x1D: root -> 0x1C)
    if (actor_.jammer() && actor_.jammerTeleportDue() && !machine_.active(0x1C)) machine_.dispatch(0x1D);

    // A screamer ready to scream (0x100B29B0) with a target screams (0x20: root -> 0x1E)
    if (actor_.screamer() && actor_.screamDue(dist) && !machine_.active(0x1E) && bestTarget(true, true))
        machine_.dispatch(0x20);
}

void BunnyController::pointForget() {
    // 0x100B22E0
    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();
}

Entity* BunnyController::target(bool alive) const {
    // 0x100B0480
    Entity* e = entityOfRef(target_);
    if (alive && e)
        if (Entity* p = e->playableGet(); p && !static_cast<Actor*>(p)->alive()) return nullptr;

    return e;
}

void BunnyController::targetSet(const Entity* e) {
    // 0x1000B810: the object's reference (ref-counted in the DLL)
    target_ = e ? g_AIFunctionTable->OBJ_ObjRefGet(e->object) : nullptr;
}

void BunnyController::targetTake(Entity* e, bool living) {
    // 0x100B2CA0
    target_ = nullptr;
    if (!e) return;
    if (living)
        if (const auto* a = dynamic_cast<const Actor*>(e->actorGet()); a && a->health() <= 0.0f) return;
    targetSet(e);
}

Entity* BunnyController::bestTarget(bool playersOnly, bool playersFirst) const {
    return actor_.bestTarget(playersOnly, playersFirst);  // vt+0x28 (0x100B0350 -> 0x10258260)
}

bool BunnyController::fresh(u32 mask) const {
    // vt+0x24 (0x100B4500)
    if ((actor_.perceived() & mask) == 0) return false;
    Entity* best = bestTarget(true, true);
    Entity* cur = target(true);
    if (best) return best != cur;
    Gear::Vec3 p;
    if (!cur && actor_.pointGet(&p)) {
        if (!pointValid_) return true;
        return point_.x != p.x || point_.y != p.y || point_.z != p.z;  // 0x10050230
    }

    return false;
}

void BunnyController::start(std::unique_ptr<Behaviour> b) {
    // 0x10253DA0 into a fresh handle, assigned to +0x58 (0x100942F0)
    BehaviourHandle h;
    actor_.startResumable(h, std::move(b));
    handle_.assign(h.record());
}

void BunnyController::handleKill(bool clearResumable) {
    // 0x10097990, then 0x100942F0 with the null record
    handle_.kill(clearResumable);
    handle_.release();
}

void BunnyController::commandStay() {
    command_.reset();                                          // 0x10259F00
    command_.goToValue(actor_.object->posGet(), 0.0001f, 0.0f);  // 0x1025A460
    command_.speed.factor2(1.0f);                              // 0x1025A5B0
    command_.sight.type = 0;                                   // 0x1025A520
    command_.look.type = 0;
}

bool BunnyController::actorCrossing(bool both) const { return actor_.crossing(both); }  // 0x10255390

}  // namespace Rabbids
