#include "rabbids/behaviours/player/behaviour_fatal_fall.h"

#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/human_puppet.h"

namespace rabbids {

void zd_BehaviourFatalFall::enter(bool) {
    // 0x100F79D0: the fall sound, weapon lowered at speed 3, action 10 driven by the command.
    actor_->playSound(0x18, sound_, -1, -1, 1);
    actor_->lowerWeapon(3.0f);
    if (HumanPuppet* p = actor_->puppet()) p->playAction(10, true, false, 0);
}

i32 zd_BehaviourFatalFall::update(f32, bool abort) {
    // 0x100FF280: stay, keeping both the sight and look on the actor's sight. No ground/death test.
    zd_EntityCommand command;
    command.stay();
    const core::Vec3 sight = actor_->object->zd_SightGet();
    command.sight.direction(sight);
    command.look.direction(sight);
    actor_->commandSubmit(command);

    return abort ? kAborted : kRunning;
}

i32 zd_BehaviourFatalFall::stop(i32 reason) {
    // 0x100F9640: stop the loop, re-equip without waiting, and convert an abort to failure.
    soundListStop(sound_);
    actor_->raiseWeapon(false);
    return reason == kAborted ? kFailed : reason;
}

}  // namespace rabbids
