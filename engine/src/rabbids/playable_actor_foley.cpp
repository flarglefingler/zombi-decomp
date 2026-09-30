// rabbids::PlayableActor's walk behaviour's foley: the first move's (its start 0x100F7DF0 arms
// it, its update 0x10100CC0 plays it) and the crouched breath its stop (0x100F9930) and update
// stop. docs/player.md, Other movement sounds.

#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"

namespace rabbids {

void PlayableActor::walkStart() {
    // 0x100F7DF0: the first-move foley armed
    walkFirstMoveTimer_ = -1.0f;
}

void PlayableActor::walkFirstMove(f32 dt, HumanPuppetFPS& puppet) {
    // 0x10100CC0 after the move (0x100F5A50). Moving faster than m_FoleyWalkFirstMoveSpeed
    // (compared with the squared speed) while armed: item 69 (PC_Fol_Walk_FirstMove) through
    // vt+0x98, and the first-person puppet (vt+0x94(1)) steps on its next frame; at or below it,
    // re-armed once m_FoleyWalkFirstMoveTime has passed
    const core::Vec3 v = moveVelocity_;  // +0x864
    const f32 v2 = (v.y * v.y + v.x * v.x) + v.z * v.z;
    if (v2 < firstMoveSpeed_ || v2 == firstMoveSpeed_) {
        if (firstMoveTime_ <= walkFirstMoveTimer_ && walkFirstMoveTimer_ != firstMoveTime_) walkFirstMoveTimer_ = -1.0f;
    } else if (walkFirstMoveTimer_ <= 0.0f && walkFirstMoveTimer_ != 0.0f) {
        zd_SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        playSound(69, list, -1, -1, 0);
        if (puppet.puppetOfType(1) == &puppet) puppet.footstepForce();  // (the actor's puppet is the first-person one)
        walkFirstMoveTimer_ = 0.0f;
    }
    // The crouched breath (voice item 15 while crouched, from the move's start; stopped when the
    // speed, vt+0x6C, drops to 0.0001): not crouched, so stopped when it holds an item
    // (0x1025C080). (The crouch isn't implemented.)
    if (crouchBreath_.item != -1) soundListStop(crouchBreath_);
    if (0.0f <= walkFirstMoveTimer_) walkFirstMoveTimer_ = walkFirstMoveTimer_ + dt;
}

void PlayableActor::walkStop() {
    // 0x100F9930: the crouched breath's list stopped (0x1025C080)
    if (crouchBreath_.item != -1) soundListStop(crouchBreath_);
}

}  // namespace rabbids
