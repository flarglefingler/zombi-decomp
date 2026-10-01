#include "rabbids/behaviour_death.h"

#include "rabbids/actor.h"
#include "rabbids/puppet.h"

namespace rabbids {

void zd_BehaviourDeath::enter(bool) {
    // 0x10262980: the health 0 (vt+0xE0(0, 0, 1)), +8 = 0, +0xC = -1, +0x50 = 0, the death's start
    // (vt+0x1A8), +0x54 = 0. (A zombie's part, vt+0xA4, and the game flow's with bit 6: not here)
    owner_->healthSet(0.0f, false, true);
    state_ = 0;
    f0C_ = -1;
    owner_->deathStart();
    started_ = false;
}

i32 zd_BehaviourDeath::update(f32, bool abort) {
    // 0x10262D80. (vt+0x184 / +0x1B0 / +0x1AC, the player's death flow, and a zombie's part: [I]
    // not mirrored.) The puppet's signal list 6006 puts it in category 2
    if (Puppet* p = owner_->puppet(); p && p->signalNow(0x1776)) p->categorySet(2);
    return abort ? kAborted : kRunning;
}

void zd_BehaviourDeath::exit(bool) {
    // 0x10262D00: (a zombie's sounds forgotten, 0x10274FF0; vt+0x1B4; vt+0x1C0 unless behaviour 3
    // may start: [I] not mirrored, the player's are the game flow's)
}

}  // namespace rabbids
