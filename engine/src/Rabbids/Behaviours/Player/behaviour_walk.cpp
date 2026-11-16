#include "Rabbids/Behaviours/Player/behaviour_walk.h"

#include <cmath>

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

void BehaviourWalk::enter(bool) {
    // 0x100F7DF0: the first-move foley armed
    firstMoveTimer_ = -1.0f;
}

i32 BehaviourWalk::update(f32 dt, bool abort) {
    // 0x10100CC0: the move and the turn (0x100F5A50), then the foley
    PlayableActor& a = *actor_;
    a.walkCommand();

    // Moving faster than m_FoleyWalkFirstMoveSpeed (compared with the squared speed) while armed:
    // item 69 (PC_Fol_Walk_FirstMove) through vt+0x98, and the first-person puppet (vt+0x94(1))
    // steps on its next frame; at or below it, re-armed once m_FoleyWalkFirstMoveTime has passed
    const core::Vec3 v = a.moveVelocity();  // +0x864
    const f32 v2 = (v.y * v.y + v.x * v.x) + v.z * v.z;
    if (v2 < a.firstMoveSpeed() || v2 == a.firstMoveSpeed()) {
        if (a.firstMoveTime() <= firstMoveTimer_ && firstMoveTimer_ != a.firstMoveTime()) firstMoveTimer_ = -1.0f;
    } else if (firstMoveTimer_ <= 0.0f && firstMoveTimer_ != 0.0f) {
        SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        a.playSound(69, list, -1, -1, 0);

        // (0x10100CC0 writes +0x7B8 / +0x7BC of the actor's puppet's kind 1, vt+0x94(1): the first
        // person's, when there's one)
        if (HumanPuppet* p = a.puppet())
            if (auto* first = dynamic_cast<HumanPuppetFPS*>(p->puppetOfKind(1))) first->footstepForce();
        firstMoveTimer_ = 0.0f;
    }

    // The crouched breath: in a crouch area (vt+0x134), voice item 15 on the frame of the first
    // move's foley (+8 = 0) into the walk's own list; stopped (0x1025C080) when it holds one and
    // the speed (vt+0x6C) has dropped to 1e-4, or out of the area
    bool stop = false;
    if (a.inCrouchArea()) {
        if (firstMoveTimer_ == 0.0f) {
            a.playSound(15, breath_, -1, -1, 1);
        } else if (breath_.item != -1 && !(0.0001f < std::fabs(a.speed()))) {
            stop = true;
        }
    } else if (breath_.item != -1) {
        stop = true;
    }

    if (stop) soundListStop(breath_);
    if (0.0f <= firstMoveTimer_) firstMoveTimer_ = firstMoveTimer_ + dt;
    return abort ? kAborted : kRunning;
}

void BehaviourWalk::exit(bool) {
    // 0x100F9930: the crouched breath's list stopped
    if (breath_.item != -1) soundListStop(breath_);
}

}  // namespace rabbids
