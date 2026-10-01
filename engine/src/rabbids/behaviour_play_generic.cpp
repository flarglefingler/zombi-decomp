#include "rabbids/behaviour_play_generic.h"

#include "rabbids/puppet.h"

namespace rabbids {

void zd_BehaviourPlayGeneric::exit(bool) {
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
