#include "Rabbids/Behaviours/Zombies/behaviour_fall.h"

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"

namespace rabbids {

void BehaviourFall::enter(bool) {
    // 0x10091670: category drives the airborne action; do not call PlayAction::enter.
    if (Puppet* p = puppet()) p->categorySet(1);
}

i32 BehaviourFall::update(f32, bool abort) {
    // 0x100917D0: flatten whichever actor axis has the larger horizontal projection.
    // This rights a tumbling pose without commanding horizontal movement.
    if (Puppet* p = puppet()) p->categorySet(1);
    const Gear::Vec3 sight = owner_->object->sightGet();
    const Gear::Vec3 up = owner_->object->bankingGet();
    Gear::Vec3 horizontal{sight.x, sight.y, 0};

    if (sight.x * sight.x + sight.y * sight.y < up.x * up.x + up.y * up.y) {
        const f32 sign = sight.z < 0 ? 1.0f : -1.0f;
        horizontal = {sign * up.x, sign * up.y, 0};
    }

    EntityCommand command;
    command.sight.direction(Gear::normalize(horizontal));
    command.sight.up = {0, 0, 1};  // 0x1025A4A0
    owner_->commandSubmit(command);

    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
