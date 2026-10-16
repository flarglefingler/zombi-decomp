#include "rabbids/bunny/bunny_actor.h"

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"

namespace rabbids {

bool BunnyActor::decayAllowed() const {
    // 0x10095C40: Actor's released flag and no active finish/loot/serum interaction.
    // [I] T203/T38: the serum callback is not mirrored and remains inactive.
    return Actor::decayAllowed() && (!finishHim_ || !finishHim_->inUse()) &&
           (!loot_ || !loot_->enterCallback().inUse());
}

void BunnyActor::decayStart() {
    // 0x10095F60: mark +0xE8B, then the enemy puppet's CharacterVFX.
    decaying_ = true;
    if (auto* p = body()) p->effects().decayStart();
}

} // namespace rabbids
