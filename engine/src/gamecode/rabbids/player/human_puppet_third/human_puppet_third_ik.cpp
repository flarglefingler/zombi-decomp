// rabbids::HumanPuppetThird's end of the object pass (its listener's event 0x2000, 0x1007FBA0):
// the steering into the DYN, the aiming IK's blend and the head's and camera box's caches.
// docs/player.md, The survivor's puppets.
#include "rabbids/interfaces.h"
#include "rabbids/player/human_puppet_third/human_puppet_third.h"

namespace rabbids {

void HumanPuppetThird::objectPassEnd() {
    // 0x1007FBA0: nothing while its object doesn't apply (its vt+0x68)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.OBJ_IsApply(object) == 0) return;
    const f32 dt = ai.TIME_GetDT();
    steering_.afterAnim(dt);  // 0x1027FAF0: the root motion, the push into the DYN
    steering_.frameEnd();     // 0x10280C20
    speed_ = steering_.measuredSpeed();  // +0x264 = +0x500
    // The aiming IK (custom flag 0x20, vt+0x118): its blend (+0x5DC) up at 20 / s toward 1, the
    // spine's, the shoulders' and the arms' bones, Neck and Head turned toward the aim (a sphere
    // cast for the ceiling, +0xAE0) and kept (+0x7D4..), +0xADC set. [I] Not mirrored (T82): the
    // blend only falls, so the bones keep the animation's
    if ((customFlags() >> 5) & 1u) {
        // (the IK itself: T82)
    } else {
        f32 b = aimingBlend_ - dt * 20.0f;
        if (b < 0.0f) b = 0.0f;
        aimingBlend_ = b;
        ceiling_ = 3.402822e+38f;
    }
    // (with +0xADC, the bones blended from the animation's toward the kept IK pose by the blend
    // and set back, SKL_LocalSet: never here, the IK doesn't run)
    if (skeleton_) {
        ai.SKL_GlobalGet(skeleton_, 0x07C159A2, &head_);    // Head into +0x668
        ai.SKL_GlobalGet(skeleton_, 0x9AB57F8A, &camBox_);  // CamBox into +0x6A8
    }
}

}  // namespace rabbids
