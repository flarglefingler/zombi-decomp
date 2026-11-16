// BunnyController's screamer state (0x1E) and a sleeper's waking by his scream.
// docs/gameplay/zombie_types.md 9.2, 9.3.

#include "Rabbids/Behaviours/Zombies/behaviour_scream.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"
#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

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

}  // namespace rabbids
