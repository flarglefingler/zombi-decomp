#include "rabbids/behaviours/behaviour_action.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

Puppet* zd_BehaviourAction::puppet() const { return owner_ ? owner_->puppet() : nullptr; }

void zd_BehaviourAction::play(i32 action, bool b1, bool b2) {
    // 0x1000EBC0
    action_ = action;
    b1_ = b1;
    b2_ = b2;
    if (action == -1) return;
    Puppet* p = puppet();
    if (!p) return;
    p->playAction(action, b1, b2, 0);  // 0x1025BF60
    kitAction_ = p->actions().kitAction();
}

void zd_BehaviourAction::playGeneric(i32 generic, bool b1, bool b2) {
    // 0x1000EC20
    generic_ = generic;
    b1_ = b1;
    b2_ = b2;
    if (generic == -1) return;
    Puppet* p = puppet();
    if (!p) return;
    p->playGenericAction(generic, b1, b2, 0);  // 0x1025BF90
    kitAction_ = p->actions().kitAction();
}

void zd_BehaviourAction::enter(bool) {
    // 0x1000E600
    Puppet* p = puppet();
    if (!p) return;
    if (action_ == -1) {
        if (generic_ != -1) {
            p->stopAction(p->actions().action());  // 0x1025BFC0
            playGeneric(generic_, b1_, b2_);
        }
    } else {
        p->stopAction(p->actions().action());
        play(action_, b1_, b2_);
    }

    // (+0x14, a sound played again through the puppet, 0x10274E90: none of the mirrored
    // behaviours carry one)
    (void)sound_;
}

void zd_BehaviourAction::exit(bool) {
    // 0x1000E720
    if (b2_) return;
    Puppet* p = puppet();
    if (!p) return;
    if (action_ != -1)
        p->stopAction(action_);  // 0x1025BFC0
    else if (generic_ != -1)
        p->stopGenericAction(generic_);  // 0x1025BFE0
}

}  // namespace rabbids
