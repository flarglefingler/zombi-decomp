#include "rabbids/entity/actor.h"

#include "rabbids/behaviours/bunny/behaviour_burn.h"

namespace rabbids {

void Actor::burnStart(const zd_Paf& paf, bool) {
    // 0x102543F0: keep one burn handle; subsequent hits do not refresh its clocks.
    if (!burn_.null()) return;
    auto b = std::make_unique<zd_BehaviourBurn>();
    b->init(paf);
    startDirect(burn_, std::move(b));
}

} // namespace rabbids
