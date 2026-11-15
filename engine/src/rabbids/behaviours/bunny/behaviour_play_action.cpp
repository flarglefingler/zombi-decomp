#include "rabbids/behaviours/bunny/behaviour_play_action.h"

#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

Puppet* zd_BehaviourPlayAction::puppet() const { return owner_ ? owner_->puppet() : nullptr; }

bool zd_BehaviourPlayAction::genericEnded(i32 generic) const {
    const Puppet* p = puppet();
    return !p || p->actions().genericDone(generic);
}

bool zd_BehaviourPlayAction::actionEnded(i32 action) const {
    const Puppet* p = puppet();
    return !p || p->actions().zd_NotPlaying(action);
}

void zd_BehaviourPlayAction::actionPlay(i32 action, bool b1, bool b2) {
    // 0x1000EBC0
    action_ = action;
    b1_ = b1;
    b2_ = b2;
    if (action == -1) return;
    if (Puppet* p = puppet()) {
        p->playAction(action, b1, b2, 0);  // 0x1025BF60
        kitAction_ = p->actions().kitAction();
    }
}

void zd_BehaviourPlayAction::enter(bool) {
    // 0x1000E600
    Puppet* p = puppet();
    if (action_ == -1) {
        if (generic_ != -1 && p) {
            p->stopAction(p->actions().action());  // 0x1025BFC0

            // 0x1000EC20 -> 0x1025BF90
            p->playGenericAction(generic_, b1_, b2_, 0);
            kitAction_ = p->actions().kitAction();
        }
    } else if (p) {
        p->stopAction(p->actions().action());
        p->playAction(action_, b1_, b2_, 0);
        kitAction_ = p->actions().kitAction();
    }

    if (soundItem_ != -1 && p) p->playSound(soundItem_, p->ownSounds(), -1, -1, 0);  // 0x10274E90
}

i32 zd_BehaviourPlayAction::update(f32, bool abort) {
    // 0x1000E770
    if (abort) return kAborted;
    if (action_ == -1 && genericEnded(generic_)) return kDone;
    if (actionEnded(action_) && generic_ == -1) return kDone;

    return kRunning;
}

}  // namespace rabbids
