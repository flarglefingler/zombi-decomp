#include "Rabbids/Behaviours/Player/behaviour_after_raise.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kTakeIn = 0x31, kTakeInFromAim = 0x36, kTakeOut = 0x1E;
}

i32 BehaviourAfterRaise::update(f32, bool) {
    // 0x100FB390 (dt and abort ignored)
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return kDone;

    // 0x100E6AC0: done unless the action is a lowering (49, 54) or the TakeOut still asked or
    // playing
    const PuppetActions& acts = p->actions();
    const i32 cur = acts.action();
    bool done;

    if (cur == kTakeIn || cur == kTakeInFromAim)
        done = false;
    else if (cur != kTakeOut)
        done = true;
    else
        done = !acts.pending(kTakeOut) && acts.notPlaying(kTakeOut);
    if (done) return kDone;

    // A run waiting (its record pending, 0x1025D940 / 0x1025D730): its command meanwhile
    if (a.behaviours().pendingNow(0x2D)) a.runCommand();

    // (the aim held, 0x100DC4B0, with the TakeOut playing: 0x32 next; no weapon to aim)
    return kRunning;
}

i32 BehaviourAfterRaise::stop(i32 reason) {
    // 0x100F8F40: done after the aim: 0x32 (not here, +8 stays 0); aborted: failed (no resumption)
    if (reason == kDone && aimed_) {
        // (StartDirect of 0x32, from 0x100EB600: the aim, not mirrored)
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

}  // namespace rabbids
