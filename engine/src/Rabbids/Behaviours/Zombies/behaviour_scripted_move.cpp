#include "Rabbids/Behaviours/Zombies/behaviour_scripted_move.h"

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {
const ScriptPhase* phaseOf(const Actor* a, u32 i) {
    auto* b = dynamic_cast<const BunnyActor*>(a);
    return b && i < b->phases().size() ? &b->phases()[i] : nullptr;
}
}  // namespace

void BehaviourScriptedMove::configure(const EntityCommand& command, i32 speedCategory, i32 animation, i32 stance,
                                      bool ragdoll, core::Vec3 sight, u32 phase) {
    // 0x100ADED0
    BehaviourMoveAndPlay::configure(command, speedCategory, animation, -1, sight);
    phaseIndex_ = phase;
    stance_ = stance;
    ragdoll_ = ragdoll;
}

void BehaviourScriptedMove::enter(bool resumed) {
    // 0x100ADA60
    BaseEnemy_Puppet* p = puppet();
    if (p) {
        p->categorySet(stance_);  // vt+0x120

        // Crawling with no leg missing (0x10266E60): a leg cut off (0x102663C0), drawn with the
        // generator: the right one when its value is even, else the left
        if (p->category(4) && !p->effects().legCut()) {
            const u32 v = g_zd_Random.step();
            p->effects().cut(v % 2 != 1 ? 0x863D09FCu : 0x060DF401u);
        }
    }

    BehaviourMoveAndPlay::enter(resumed);  // 0x100AA610
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);  // (0x10093B80: a copy)
    if (owner_ && ph && !ph->cutAnimOnHit) owner_->behavioursMutable().maskSet(owner_->behaviours().mask() & ~4u);
    if (p && p->category(2)) {
        // A dead body's stance: the actor's health to 0 (vt+0xE0(0, 0, 1)), its +0x2C4 cleared
        // (0x10254E80), the generic action kept at the exit (+0x31C), the actor's +0xE8A (its time
        // dead waits for the ragdoll, BunnyActor vt+0x184)
        owner_->healthSet(0.0f, false, true);
        keepGeneric_ = true;
        if (auto* b = dynamic_cast<BunnyActor*>(owner_)) b->deadStanceSet();
    }

    if (ragdoll_ && p) {
        // The puppet in category 2, its +0x284, its ragdoll started (0x10276080(0x35, 0.1))
        p->categorySet(2);
        p->ragdollUsedSet(true);
        p->ragdollCommand(0x35, 0.1f);
    }
}

i32 BehaviourScriptedMove::update(f32 dt, bool abort) {
    // 0x100ADD30: cut on a dispatched hit; a trigger either throughout the move or
    // after reaching the destination and beginning its wait animation.
    if (abort) return kAborted;
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);
    if (!ph) return BehaviourMoveAndPlay::update(dt, false);
    const bool hit = ph->cutAnimOnHit && owner_->pafThisFrame();
    if (!ph->checkAtDestination && ph->trigger.hasMethod() && ph->trigger.run() != 0) return kDone;
    if (hit) return kDone;

    const i32 result = BehaviourMoveAndPlay::update(dt, false);  // 0x100AA6B0
    if (result == kRunning && phase_ == 3 && ph->trigger.hasMethod() && ph->trigger.run() != 0) return kDone;
    return result;
}

void BehaviourScriptedMove::exit(bool aborted) {
    // 0x100ADC50
    BehaviourMoveAndPlay::exit(aborted);  // 0x100AA670
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);
    if (owner_ && ph && !ph->cutAnimOnHit) owner_->behavioursMutable().maskSet(owner_->behaviours().mask() | 4u);
    if (BaseEnemy_Puppet* p = puppet()) p->steeringMutable().noGravityHoldSet(false);  // vt+0xD4 +0x1B4
}

}  // namespace rabbids
