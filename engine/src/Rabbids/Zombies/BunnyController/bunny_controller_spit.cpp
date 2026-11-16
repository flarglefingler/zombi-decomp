// The zombie's brain's spitter parts (Rabbids/Zombies/BunnyController/bunny_controller.h; docs/gameplay/
// zombie_types.md 5.2): the engage state's spit branch and state 0x1D.

#include "Rabbids/Behaviours/Zombies/behaviour_generic_action.h"
#include "Rabbids/Behaviours/Zombies/behaviour_spit.h"
#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"
#include "Rabbids/Entity/actor.h"

namespace rabbids {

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

}  // namespace rabbids
