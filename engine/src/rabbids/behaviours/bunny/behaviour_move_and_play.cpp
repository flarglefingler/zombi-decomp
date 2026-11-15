#include "rabbids/behaviours/bunny/behaviour_move_and_play.h"

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"

namespace rabbids {

void zd_BehaviourMoveAndPlay::configure(const zd_EntityCommand& command, i32 speedCategory, i32 generic, i32 soundItem,
                                        core::Vec3 sight) {
    // 0x100AA870
    zd_BehaviourPathMove::configure(command, speedCategory, speedCategory != 0);
    generic_ = generic;
    soundItem_ = soundItem;
    sight_ = sight;
}

void zd_BehaviourMoveAndPlay::enter(bool resumed) {
    // 0x100AA610
    zd_BehaviourPathMove::enter(resumed);
    phase_ = 1;
    if (soundItem_ != -1)
        if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->playSound(soundItem_, p->ownSounds(), -1, -1, 0);
}

void zd_BehaviourMoveAndPlay::face() {
    // 0x100AA4D0
    if (sight_.x == 0.0f && sight_.y == 0.0f && sight_.z == 0.0f) {
        // A fresh command with the sight and the look of the one it was given (0x10259CA0 twice)
        zd_EntityCommand o;
        o.sight = command_.sight;
        o.look = command_.look;
        zd_EntityCommand c;
        c.merge(o);
        owner_->commandSubmit(c);  // 0x1025B880

        return;
    }

    if (BaseEnemy_Puppet* p = puppet()) p->pendingSightSet(sight_);  // +0xD4
}

i32 zd_BehaviourMoveAndPlay::update(f32 dt, bool abort) {
    // 0x100AA6B0
    if (abort) return kAborted;
    i32 r = kRunning;
    if (phase_ == 1) {
        r = zd_BehaviourPathMove::update(dt, false);
        if (r == kDone) {
            phase_ = 2;
            r = kRunning;
        }
    }

    if (phase_ != 2) {
        if (phase_ == 3) {
            BaseEnemy_Puppet* p = puppet();
            if (!p || p->actions().genericDone(generic_)) return kDone;  // 0x1025BEA0
            face();
        }

        return r;
    }

    if (generic_ == -1) return kDone;
    face();
    if (BaseEnemy_Puppet* p = puppet()) {
        p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
        kitAction_ = p->actions().kitAction();
    }

    phase_ = 3;
    return r;
}

void zd_BehaviourMoveAndPlay::exit(bool aborted) {
    // 0x100AA670
    zd_BehaviourPathMove::exit(aborted);
    if (!keepGeneric_ && generic_ != -1 && phase_ == 3)
        if (BaseEnemy_Puppet* p = puppet()) p->stopGenericAction(generic_);  // 0x1025BFE0
}

}  // namespace rabbids
