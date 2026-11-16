#include "Rabbids/Player/PlayableActor/playable_actor.h"

#include <algorithm>

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/HumanPuppetThird/human_puppet_third.h"

namespace rabbids {

void PlayableActor::burnUpdate(f32 dt) {
    // 0x100E1260, after spit/water effects in 0x100DB2E0. This is the
    // third-person puppet's FX item 0, not an invented screen-space overlay.
    // The timer stops counting once dead; incoming 0x200 pafs rearm it to 3 s.
    if (healthOf(false) > 0) burnTime_ = std::max(0.0f, burnTime_ - dt);
    auto* third = puppet_ ? dynamic_cast<HumanPuppetThird*>(puppet_->puppetOfKind(2)) : nullptr;
    if (!third || third->fxItemRunning(0) == (burnTime_ > 0)) return;
    if (burnTime_ > 0)
        third->fxItemStart(0); // 0x1007E9E0
    else
        third->fxItemStop(0);             // 0x1007EAB0
}

} // namespace rabbids
