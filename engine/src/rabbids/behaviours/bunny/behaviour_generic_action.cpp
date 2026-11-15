#include "rabbids/behaviours/bunny/behaviour_generic_action.h"

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"

namespace rabbids {

void zd_BehaviourGenericAction::configure(i32 generic, i32 soundItem, const zd_EntityCommand& command, bool b1, bool b2,
                                          f32 duration) {
    // 0x10263860
    generic_ = generic;
    soundItem_ = soundItem;
    b1_ = b1;
    action_ = -1;
    duration_ = duration;
    b2_ = b2;
    command_.reset();
    command_.merge(command);
}

void zd_BehaviourGenericAction::enter(bool resumed) {
    // 0x10263630 (the puppet through the actor's vt+0xA4)
    if (generic_ == 0x10000)
        if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(puppet())) {
            i32 m = mode_;
            if (m == 4) m = p->speedCategory();  // +0x944
            if (m == 0)
                generic_ = 0x10000;
            else if (m == 1)
                generic_ = 0x10001;
            else if (m == 2)
                generic_ = 0x10002;
        }
    zd_BehaviourPlayAction::enter(resumed);  // 0x1000E600
    if (resumed) return;
    timer_ = duration_;
    untilEnd_ = duration_ == 0.0f;
    if (generic_ == -1 && action_ == -1) untilEnd_ = false;
}

i32 zd_BehaviourGenericAction::update(f32 dt, bool abort) {
    // 0x102636F0
    f32 t = timer_ - dt;
    if (0.0f <= -t) t = 0.0f;
    timer_ = t;
    if (abort || generic_ != -1 || action_ != -1) {
        i32 r = kRunning;
        if (abort)
            r = kAborted;
        else if ((action_ == -1 && genericEnded(generic_)) || (actionEnded(action_) && generic_ == -1))
            r = kDone;
        if (r != kRunning) return r;
    }

    if (owner_) owner_->commandSubmit(command_);  // 0x1025B880
    if (!untilEnd_ && timer_ == 0.0f) return kDone;
    return kRunning;
}

}  // namespace rabbids
