#include "Rabbids/Behaviours/Zombies/behaviour_paired_bunny.h"

#include "Rabbids/Entity/actor.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Puppet/steering.h"

namespace rabbids {

i32 BehaviourPairedBunny::update(f32, bool abort) {
    // 0x10091A60
    return pairedUpdate(abort, false, &placeThunk);
}

void BehaviourPairedBunny::exit(bool) {
    // 0x10091790
    owner_->followModeSet(0);
    if (Puppet* p = owner_->puppet()) p->updateDelegateSet(nullptr, nullptr);
}

void BehaviourPairedBunny::place() {
    // 0x10091EB0
    Puppet* p = owner_->puppet();
    if (!p) return;
    core::Mat4 before;
    const core::Mat4 m = placement(before);
    SteeringTarget t;  // 0x100909D0

    t.pos = {m.m[12], m.m[13], m.m[14]};
    t.dir = {m.m[4], m.m[5], m.m[6]};
    t.up = {m.m[8], m.m[9], m.m[10]};
    t.look = t.dir;
    p->place(t);  // vt+0xD8
}

}  // namespace rabbids
