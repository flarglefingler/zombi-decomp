#include "Rabbids/Entity/Actor.h"

#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"

namespace Rabbids {

void Actor::burnStart(const DamageInfo& paf, bool) {
    // 0x102543F0: keep one burn handle; subsequent hits do not refresh its clocks.
    if (!burn_.null()) return;
    auto b = std::make_unique<BehaviourBurn>();
    b->init(paf);
    startDirect(burn_, std::move(b));
}

} // namespace Rabbids
