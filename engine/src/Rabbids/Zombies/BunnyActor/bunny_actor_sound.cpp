#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include <cmath>

#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void BunnyActor::smellSoundUpdate() {
    // 0x100957C0: no animation request. Sound kit item 6 follows this puppet while a living
    // player is close and the actor has no perceived stimulus. Dead actors also use this path.
    auto* puppet = dynamic_cast<BunnyPuppet*>(body());
    if (!puppet) return;

    const bool playing = puppet->smellSoundOn();
    const u32 stimulus = health() > 0.0f ? perceived() : 0;
    PlayerManager* manager = PlayerManager::instance();
    const PlayableActor* first = nullptr;

    for (u32 i = 0; manager && i < 4; i++) {
        const Player* slot = manager->player(i);
        if (slot && slot->state == 0 && slot->actor) {
            first = slot->actor;
            break;
        }
    }

    if (first && stimulus == 0) {
        const f32 range = first->smellDistance() + (playing ? m_SmellDistanceOffset : 0.0f);
        const core::Vec3 at = object->posGet();
        for (u32 i = 0; i < 4; i++) {
            const Player* slot = manager->player(i);

            // 0x1019A350 tests the player's health, not its camera or head-health field.
            if (!slot || slot->state != 0 || !slot->actor || slot->actor->health() <= 0.0f) continue;
            const core::Vec3 delta = slot->actor->object->posGet() - at;
            const f32 distance = std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
            if (distance < range) {
                if (!playing) puppet->smellSoundStart();
                return;
            }
        }
    }

    if (playing) puppet->smellSoundStop();
}

}  // namespace rabbids
