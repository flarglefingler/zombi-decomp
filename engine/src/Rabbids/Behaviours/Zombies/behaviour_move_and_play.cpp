#include "Rabbids/Behaviours/Zombies/behaviour_move_and_play.h"

#include "Rabbids/Entity/actor.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"

namespace rabbids {

void BehaviourMoveAndPlay::configure(const EntityCommand& command, i32 speedCategory, i32 generic, i32 soundItem,
                                     core::Vec3 sight) {
    // 0x100AA870
    BehaviourPathMove::configure(command, speedCategory, speedCategory != 0);
    generic_ = generic;
    soundItem_ = soundItem;
    sight_ = sight;
}

void BehaviourMoveAndPlay::enter(bool resumed) {
    // 0x100AA610
    BehaviourPathMove::enter(resumed);
    phase_ = 1;
    if (soundItem_ != -1)
        if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->playSound(soundItem_, p->ownSounds(), -1, -1, 0);
}

void BehaviourMoveAndPlay::face() {
    // 0x100AA4D0
    if (sight_.x == 0.0f && sight_.y == 0.0f && sight_.z == 0.0f) {
        // A fresh command with the sight and the look of the one it was given (0x10259CA0 twice)
        EntityCommand o;
        o.sight = command_.sight;
        o.look = command_.look;
        EntityCommand c;
        c.merge(o);
        owner_->commandSubmit(c);  // 0x1025B880

        return;
    }

    if (BaseEnemy_Puppet* p = puppet()) p->pendingSightSet(sight_);  // +0xD4
}

i32 BehaviourMoveAndPlay::update(f32 dt, bool abort) {
    // 0x100AA6B0
    if (abort) return kAborted;
    i32 r = kRunning;
    if (phase_ == 1) {
        r = BehaviourPathMove::update(dt, false);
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

void BehaviourMoveAndPlay::exit(bool aborted) {
    // 0x100AA670
    BehaviourPathMove::exit(aborted);
    if (!keepGeneric_ && generic_ != -1 && phase_ == 3)
        if (BaseEnemy_Puppet* p = puppet()) p->stopGenericAction(generic_);  // 0x1025BFE0
}

}  // namespace rabbids
