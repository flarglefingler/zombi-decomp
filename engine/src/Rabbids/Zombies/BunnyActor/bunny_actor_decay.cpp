#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Managers/enemy_manager.h"
#include "Rabbids/Managers/entity_manager.h"

namespace rabbids {

bool BunnyActor::deathCounting() const {
    // 0x10096010: base death clock, then the previous survivor's killed flag and empty loot.
    if (!Actor::deathCounting()) return false;
    if (!playerZombie_) return true;
    const auto* loot = instanceOf<AI_InteractiveObjectCallback>(object);  // 0x10093150

    return playerZombieKilled_ && (!loot || loot->entryCount() == 0);
}

void BunnyActor::deactivated() {
    // vt+0xBC (0x10097D80). [I] +0x18's optional gate (its vt+8 must hold for the destruction, none
    // by default: docs/deviations.md T203) has no host representation: the null-gate path.
    Actor::deactivated();  // 0x10255420
    if (!(health() <= 0.0f) || !deathCounting()) return;
    if (EnemyManager* m = EnemyManager::instance()) m->unregisterEnemy(object);  // the AI manager's +0x54
    sonar_.unregister();                                                         // 0x101F12C0
    if (EntityManager* m = EntityManager::instance()) m->destroyAdd(this);       // 0x102A7010
}

bool BunnyActor::decayAllowed() const {
    // 0x10095C40: Actor's released flag and no active finish/loot/serum interaction.
    return Actor::decayAllowed() && (!m_finishHimCallback || !m_finishHimCallback->inUse()) &&
           !m_takeSerumCallback->inUse() && (!loot_ || !loot_->enterCallback().inUse());
}

void BunnyActor::decayStart() {
    // 0x10095F60: mark +0xE8B, then the enemy puppet's CharacterVFX.
    decaying_ = true;
    if (auto* p = body()) p->effects().decayStart();
}

} // namespace rabbids
