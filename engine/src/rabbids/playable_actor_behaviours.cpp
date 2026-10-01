// rabbids::PlayableActor's behaviours (rabbids::Entity's part): their starts (0x10253F60 direct,
// 0x10253DA0 resumable), the arms' behaviour started each frame (vt+0x48's end, 0x100DBC9A) and the
// resolution of the move command (vt+0x50 -> 0x102531D0 -> 0x1025B300). docs/player.md,
// Behaviours.

#include "rabbids/behaviour_arms.h"
#include "rabbids/behaviour_table.h"
#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"

namespace rabbids {

void PlayableActor::startDirect(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b) {
    // 0x10253F60
    if (!b || !zd_BehaviourSlotGet(b->id())) {
        h.release();  // (the behaviour deleted)
        return;
    }
    b->actorSet(this);  // vt+0x30
    behaviours_.schedule(h, std::move(b), false);
}

void PlayableActor::startResumable(zd_BehaviourHandle& h, i32 id) {
    // 0x10253DA0. (Its gate, +0x18's vt+8, and the rewrite of the request by +0x18's vt+0x48: [I]
    // +0x18 is null for the player.) The table's factory makes the behaviour that's scheduled.
    std::unique_ptr<zd_Behaviour> b = zd_BehaviourSlotGet(id) ? zd_BehaviourCreate(id) : nullptr;
    if (!b) {
        h.release();
        return;
    }
    b->actorSet(this);
    behaviours_.schedule(h, std::move(b), true);
}

void PlayableActor::armsStart() {
    // 0x100DB340's 0x100DBC9A..0x100DBD7A: out of deep water (FUN_10273F90(pup, 1.2): no water
    // here), unless 0x58 (the arms in deep water) runs, 0x13 (the arms' with channel 0x40, which
    // the mask leaves out) or else 0x12 when it may start; the handle released at once
    if (isRunning(0x58)) return;
    zd_BehaviourHandle h;
    if (canDo(0x13, false)) {
        startDirect(h, zd_BehaviourCreate(0x13));
    } else if (canDo(0x12, false)) {
        startDirect(h, std::make_unique<zd_BehaviourArms>());  // 0x100D8510
    }
}

void PlayableActor::commandResolve() {
    // 0x1025B300: with the follow mode (+0x1A4) 0; 2 (a ladder) pushes nothing, 1 places the
    // puppet at the actor (vt+0xB0(1, 0, 1): no mode-1 user here)
    if (!puppet_ || followMode_ != 0) return;
    zd_CommandContext ctx;
    ctx.maxSpeed = maxSpeed();  // vt+0x64
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    ctx.look = puppet_->look();             // the puppet's vt+0xFC
    ctx.sight = {m.m[4], m.m[5], m.m[6]};   // vt+0x2C
    ctx.position = object->zd_PosGet();     // vt+0x18
    ctx.eye = eye();                        // vt+0x5C
    ctx.up = {m.m[8], m.m[9], m.m[10]};     // vt+0x34
    ctx.puppetPos = lastPuppetPos_;         // +0x188
    ctx.i14C = -1;                          // +0x14C ([I] not traced)
    puppet_->targetSet(zd_EntityCommandResolve(command_, ctx));  // vt+0x110
}

}  // namespace rabbids
