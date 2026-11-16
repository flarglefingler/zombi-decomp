#include "Rabbids/Behaviours/Player/behaviour_after_raise.h"

#include "Rabbids/Behaviours/Player/behaviour_aim.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace Rabbids {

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

    // The aim held (0x100DC4B0) with 30 Weapon_TakeOut the puppet's action: +8 set and done, and the
    // stop starts the aim (the same test as the weapon switch's, behaviour_weapon_switch.cpp); else
    // running, whatever the abort (the original ignores it)
    if (!a.aimWanted() || acts.action() != kTakeOut) return kRunning;
    aimed_ = true;

    return kDone;
}

i32 BehaviourAfterRaise::stop(i32 reason) {
    // 0x100F8F40 (shared with the weapon switch, 0x10104290): done with +8: the aim (0x100EB600, its +8 =
    // 0: the take-out's) started directly (0x10253F60); aborted: failed (no resumption)
    if (reason == kDone) {
        if (aimed_ && actor_) {
            auto aim = std::make_unique<BehaviourAim>();
            aim->modeSet(0);
            BehaviourHandle h;
            actor_->startDirect(h, std::move(aim));
        }
    } else if (reason == kAborted) {
        return kFailed;
    }

    return reason;
}

}  // namespace Rabbids
