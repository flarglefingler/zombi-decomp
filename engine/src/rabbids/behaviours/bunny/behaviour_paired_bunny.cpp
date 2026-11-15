#include "rabbids/behaviours/bunny/behaviour_paired_bunny.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/puppet/steering.h"

namespace rabbids {

i32 zd_BehaviourPairedBunny::update(f32, bool abort) {
    // 0x10091A60
    return pairedUpdate(abort, false, &placeThunk);
}

void zd_BehaviourPairedBunny::exit(bool) {
    // 0x10091790
    owner_->followModeSet(0);
    if (Puppet* p = owner_->puppet()) p->updateDelegateSet(nullptr, nullptr);
}

void zd_BehaviourPairedBunny::place() {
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
