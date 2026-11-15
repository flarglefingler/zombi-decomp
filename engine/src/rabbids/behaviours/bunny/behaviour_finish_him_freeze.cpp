#include "rabbids/behaviours/bunny/behaviour_finish_him_freeze.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

namespace {
// 0x1025BF00: the puppet's 0x102735D0 (the speed when `action` is the wanted one)
void speedSet(Actor* a, i32 action, f32 speed) {
    if (Puppet* p = a ? a->puppet() : nullptr) p->actions().speedSet(action, speed);
}

i32 currentAction(Actor* a) {
    const Puppet* p = a ? a->puppet() : nullptr;
    return p ? p->actions().action() : -1;  // +0xE8
}
}  // namespace

void zd_BehaviourFinishHimFreeze::enter(bool) {
    // 0x100916B0
    time_ = 0.0f;
    duration_ = 0.1f;
    const Puppet* p = owner_ ? owner_->puppet() : nullptr;
    const f32 speed = p ? p->actions().speed() : 1.0f;  // 0x1025BD40
    speed_ = 0.0f <= speed - 0.01f ? speed : 0.01f;
}

i32 zd_BehaviourFinishHimFreeze::update(f32 dt, bool abort) {
    // 0x100919D0
    const i32 action = currentAction(owner_);
    f32 r = time_ / duration_;
    if (1.0f - r < 0.0f) r = 1.0f;
    speedSet(owner_, action, (0.01f - speed_) * r + speed_);
    const i32 result = abort ? kAborted : kRunning;
    time_ = time_ + dt;

    return result;
}

void zd_BehaviourFinishHimFreeze::exit(bool) {
    // 0x10091760
    speedSet(owner_, currentAction(owner_), speed_);
}

}  // namespace rabbids
