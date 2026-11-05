#include "rabbids/bunny/bunny_actor.h"

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/class_registration.h"

namespace rabbids {

bool BunnyActor::deathCounting() const {
    // 0x10096010: base death clock, then the previous survivor's killed flag and empty loot.
    if (!Actor::deathCounting()) return false;
    if (!playerZombie_) return true;
    const auto* loot = instanceOf<AI_InteractiveObjectCallback>(object);  // 0x10093150
    return playerZombieKilled_ && (!loot || loot->entryCount() == 0);
}

bool BunnyActor::decayAllowed() const {
    // 0x10095C40: Actor's released flag and no active finish/loot/serum interaction.
    return Actor::decayAllowed() && (!finishHim_ || !finishHim_->inUse()) && !serum_->inUse() &&
           (!loot_ || !loot_->enterCallback().inUse());
}

void BunnyActor::decayStart() {
    // 0x10095F60: mark +0xE8B, then the enemy puppet's CharacterVFX.
    decaying_ = true;
    if (auto* p = body()) p->effects().decayStart();
}

} // namespace rabbids
