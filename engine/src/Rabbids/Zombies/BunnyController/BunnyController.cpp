#include "Rabbids/Zombies/BunnyController/BunnyController.h"

#include <cmath>

#include "Gear/Logging/Log.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.h"
#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

// BunnyController (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_controller.cpp               (no class of its own)
//   bunny_controller_finish_him.cpp    (no class of its own)
//   bunny_controller_scream.cpp        (no class of its own)
//   bunny_controller_spit.cpp          (no class of its own)
//   bunny_controller_stuck.cpp         (no class of its own)
//   bunny_controller_teleport.cpp      (no class of its own)

namespace Rabbids {

// The controller's construction, its tick and its helpers; its states are
// Rabbids/Zombies/BunnyController/BunnyControllerStates.cpp.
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

// The default controller's part in the player's finishing blow: the freeze (state 8) and its end.
// docs/gameplay/melee.md 6, docs/gameplay/zombies.md 4.
void BunnyController::finishHimFreeze() {
    // 0x10096320 (called by the actor's begin delegate 0x10098AD0 on its +0x2F0): the dispatch
    // follows whether or not the handle held a behaviour
    if (!handle_.null()) handleKill(true);
    machine_.dispatch(9);
}

void BunnyController::finishHimRelease() {
    // 0x100990E0 (the end delegate 0x100991A0)
    if (!handle_.null()) handleKill(false);
    machine_.dispatch(0x12);
}

void BunnyController::finishHimEnter() {
    // 0x100B7BA0: behaviour 0x59 (the table's, or the class 0x10324200 when the slot has no
    // factory) started resumable into the handle
    std::unique_ptr<Behaviour> b = bunnyBehaviourTable().create(0x59);
    if (!b) b = std::make_unique<BehaviourFinishHimFreeze>();
    start(std::move(b));
}

// BunnyController's screamer state (0x1E) and a sleeper's waking by his scream.
// docs/gameplay/zombie_types.md 9.2, 9.3.
namespace {
// The reference's entity when it's alive (an entity with no actor counts; vt+0xAC, +0x1B4)
Entity* living(OBJRef* ref) {
    Entity* e = entityOfRef(ref);
    if (!e) return nullptr;
    if (const auto* a = dynamic_cast<const Actor*>(e->actorGet()); a && a->health() <= 0.0f) return nullptr;
    return e;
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

    std::unique_ptr<Behaviour> made = actor_.behaviourTable().create(0x5A);
    auto* scream = dynamic_cast<BehaviourScream*>(made.get());
    if (!scream) {
        made = std::make_unique<BehaviourScream>();
        scream = static_cast<BehaviourScream*>(made.get());
    }

    scream->configure(target_);  // vt+0x34
    start(std::move(made));      // 0x10253DA0, into +0x58
}

void BunnyController::screamExit() {
    // 0x100B68F0: every exit rearms his clock
    actor_.screamRearm();
}

void BunnyController::screamUpdate() {
    // 0x100B5820: once the scream's over, the handle let go and the hub (0x19)
    if (handle_.null() || !handle_.ended()) return;
    handle_.release();
    machine_.dispatch(0x19);
}

bool BunnyController::sleeperWake() {
    // 0x100963E0
    if (!machine_.active(0xA)) return false;
    const Puppet* first = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!first || !first->category(6)) return false;
    machine_.dispatch(0x19);

    return true;
}

// The zombie's brain's spitter parts (Rabbids/Zombies/BunnyController/BunnyController.h; docs/gameplay/
// zombie_types.md 5.2): the engage state's spit branch and state 0x1D.
bool BunnyController::engageSpit(Entity* target, f32 d, bool crawling, bool hitOk) {
    // 0x100B38FC: a spitter not crawling, in range (0x10098FF0)
    if (crawling || !actor_.spitter() || !actor_.spitRange(d)) return false;

    // Facing and looking at the target (0x1000CBA0, 0x1025A4E0 twice), submitted (0x1025B880)
    EntityCommand c;
    c.sight.entity(target);
    c.look.entity(target);
    actor_.commandSubmit(c);

    // A living player and the spit ready (0x10098DB0): state 0x1D (event 0x1F)
    if (hitOk && actor_.canSpit(target)) {
        machine_.dispatch(0x1F);
        return true;
    }

    // From m_Spitter_LongRangeSpitRadius on, the chase goes on; under it, it stays and stares:
    // behaviour 0 with the aggressive wait (0x100AFA10 -> 0x10263860(0x2000003, −1, the command,
    // 1, 0, 0)), resumable (0x10253DA0) into +0x58
    if (actor_.spitLongRange() <= d) return true;
    if (actor_.isRunning(0)) return true;  // 0x1025DA10(0)
    if (!handle_.null()) handleKill(true);  // 0x10093A10, 0x10097990(.., 1), 0x100942F0(null)
    EntityCommand s;
    s.sight.entity(target);
    s.look.entity(target);
    std::unique_ptr<BehaviourGenericAction> b;
    std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(0);
    if (auto* g = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<BehaviourGenericAction>(0);
    }

    b->configure(0x2000003, -1, s, true, false, 0.0f);
    start(std::move(b));
    return true;
}

void BunnyController::spitEnter() {
    // 0x100B8A30: the target (+0x5C's entity; none when its actor is dead), behaviour 0x55 (the
    // table's, 0x1025D300, else 0x100ADF10) configured with it (0x100AE6F0) and started resumable
    // into +0x58; the spit's clock rearmed
    Entity* t = entityOfRef(target_);
    if (t) {
        const auto* a = dynamic_cast<const Actor*>(t->actorGet());  // vt+0xAC
        if (a && a->health() <= 0.0f) t = nullptr;
    }

    std::unique_ptr<Behaviour> made = actor_.behaviourTable().create(0x55);
    auto* spit = dynamic_cast<BehaviourSpit*>(made.get());
    if (!spit) {
        made = std::make_unique<BehaviourSpit>();
        spit = static_cast<BehaviourSpit*>(made.get());
    }

    spit->configure(t);
    start(std::move(made));  // 0x10253DA0, 0x100942F0 into +0x58
    actor_.spitRearm();
}

void BunnyController::spitUpdate() {
    // 0x100B5EE0: the spit over, the hub (0x19) and the grab's cool-down flag (+0xE58) cleared
    if (!handle_.null() && handle_.ended()) {
        handle_.release();
        machine_.dispatch(0x19);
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
    std::unique_ptr<BehaviourGenericAction> b;
    std::unique_ptr<Behaviour> made = actor.behaviourTable().create(0);
    if (auto* g = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<BehaviourGenericAction>(0);
    }

    b->configure(generic, -1, command, false, true, 0.0f);
    return b;
}
}  // namespace

// The old bunny_controller_stuck.cpp was not on the -ffp-contract=off list: its sums are fused, as the DLL's.
#pragma clang fp contract(on)
void BunnyController::stuckEnter() {
    // 0x100B8D70: entered (+0x159); a stay (the target's actor, vt+0xAC, is asked for and unused);
    // lying still (generic 8), started resumable into +0x58; step 0 (+0x168)
    stuckEntered_ = true;
    commandStay();
    start(stuckGeneric(actor_, 8, command_));
    stuckStep_ = 0;
}

void BunnyController::stuckExit() {
    // 0x100B6A50: the tick sends it back
    stuckEntered_ = false;
}

void BunnyController::stuckUpdate() {
    // 0x100B6080. d: the distance to its target (+0x5C) while the target's actor (vt+0xAC) lives
    // (+0x1B4 > 0), −1 without one
    f32 d = -1.0f;
    if (Entity* t = entityOfRef(target_)) {
        const auto* a = dynamic_cast<const Actor*>(t->actorGet());
        if (!(a && a->health() <= 0.0f)) {
            const Gear::Vec3 p = actor_.object->posGet(), q = t->object->posGet();
            const f32 x = q.x - p.x, y = q.y - p.y, z = q.z - p.z;
            d = std::sqrt(x * x + y * y + z * z);
        }
    }

    // Each step's generic replaces the last: a stay, then behaviour 0, resumable into +0x58
    const auto play = [this](i32 generic, u32 step) {
        commandStay();
        start(stuckGeneric(actor_, generic, command_));
        stuckStep_ = step;
    };

    switch (stuckStep_) {
        case 0: {
            // 0x100B6080: the fake former survivor ignores detector stimuli. It wakes as soon as
            // DRC application 0xC's inventory reports any cricket bat (item 6) through 0x101F6E30.
            // Other stuck zombies instead wait for a fresh 0x3113 stimulus.
            bool wake = false;
            if (actor_.fakePlayerZombie()) {
                const DRCManager* drc = DRCManager::instance();  // 0x102AABF0(0xC)
                const AppInventory* inventory = drc ? drc->inventory() : nullptr;
                wake = inventory && inventory->countOf(6) > 0;
            } else {
                wake = fresh(0x3113);
            }

            if (wake) play(9, 1);  // waking
            break;
        }
        case 1:
            // Once the wake has ended: its best target (vt+0x28(1, 1)) taken while it lives, waiting
            if (!handle_.null() && !handle_.ended()) return;
            commandStay();
            targetTake(bestTarget(true, true), true);
            start(stuckGeneric(actor_, 10, command_));
            stuckStep_ = 2;

            break;
        case 2:
            // Aggressive within 6 m; with no target, lying still again
            if (0.0f <= d && d < 6.0f)
                play(11, 3);
            else if (d < 0.0f)
                play(8, 0);

            break;
        case 3:
            // Waiting again outside [0, 8] m
            if (!(0.0f <= d && d <= 8.0f)) play(10, 2);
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
    std::unique_ptr<Behaviour> made = actor_.behaviourTable().create(0x50);
    auto* teleport = dynamic_cast<BehaviourJammerTeleport*>(made.get());
    if (!teleport) {
        made = std::make_unique<BehaviourJammerTeleport>();
        teleport = static_cast<BehaviourJammerTeleport*>(made.get());
    }

    teleport->configure(reappearTarget_);  // vt+0x34
    start(std::move(made));  // 0x10253DA0, into +0x58
}

void BunnyController::teleportUpdate() {
    // 0x100B5430: once the teleport's over, the target and the perception forgotten again, the
    // re-attack's clock started (+0x15C = 0), the handle let go, the hub (0x19), +0xE58 cleared
    if (handle_.null() || !handle_.ended()) return;
    target_ = nullptr;
    actor_.perceptionForget();
    reappear_ = 0.0f;
    handle_.release();
    machine_.dispatch(0x19);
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
    if (!(actor_.jammerReattackIn() + actor_.jammerReattackTime() + actor_.jammerReappearIn() +
              actor_.jammerReappearTime() <
          reappear_))
        return;
    if (!target(true)) {
        if (living(reappearTarget_)) {
            actor_.forceTorchSet();
            if (Puppet* p = actor_.puppet() ? actor_.puppet()->puppetOfKind(0) : nullptr)  // vt+0x94(0)
                p->playSoundAt(0x3A, p->wetSoundList(), p->object, -1, -1, 0);
        }

        machine_.dispatch(0x19);
    }

    reappear_ = -1.0f;
    reappearTarget_ = nullptr;
}

}  // namespace Rabbids
