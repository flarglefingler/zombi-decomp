#include "rabbids/behaviours/bunny/behaviour_fall.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

void zd_BehaviourFall::enter(bool) {
    // 0x10091670: category drives the airborne action; do not call PlayAction::enter.
    if (Puppet* p = puppet()) p->categorySet(1);
}

i32 zd_BehaviourFall::update(f32, bool abort) {
    // 0x100917D0: flatten whichever actor axis has the larger horizontal projection.
    // This rights a tumbling pose without commanding horizontal movement.
    if (Puppet* p = puppet()) p->categorySet(1);
    const core::Vec3 sight = owner_->object->zd_SightGet();
    const core::Vec3 up = owner_->object->zd_BankingGet();
    core::Vec3 horizontal{sight.x, sight.y, 0};

    if (sight.x * sight.x + sight.y * sight.y < up.x * up.x + up.y * up.y) {
        const f32 sign = sight.z < 0 ? 1.0f : -1.0f;
        horizontal = {sign * up.x, sign * up.y, 0};
    }

    zd_EntityCommand command;
    command.sight.direction(core::normalize(horizontal));
    command.sight.up = {0, 0, 1};  // 0x1025A4A0
    owner_->commandSubmit(command);

    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
