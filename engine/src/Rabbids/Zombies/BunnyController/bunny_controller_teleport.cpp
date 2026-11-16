// BunnyController's radar jammer states: the teleport (0x1C) and the re-attack after it (state
// 0x11's update). docs/gameplay/zombie_types.md 8.2.

#include "Rabbids/Behaviours/Zombies/behaviour_teleport.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"
#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Library/interfaces.h"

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

}  // namespace rabbids
