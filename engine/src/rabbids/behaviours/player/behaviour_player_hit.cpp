#include "rabbids/behaviours/player/behaviour_player_hit.h"

#include "rabbids/entity/actor.h"

namespace rabbids {

void zd_BehaviourPlayerHit::enter(bool resumed) {
    // 0x100F7450: first person, no reaction animation
    animate_ = false;
    hitEnter(resumed);
}

void zd_BehaviourPlayerHit::hitEnter(bool resumed) {
    // 0x100F7240
    const bool wasAlive = owner_->healthOf(false) != 0.0f;  // 0x10255200(0)
    zd_BehaviourHit::enter(resumed);                          // 0x10260620
    const bool dead = owner_->healthOf(false) == 0.0f;
    if (!wasAlive) return;

    // The reaction (vt+0x140 with level 2: the player's 0x100DF5C0 gives the generic 0x80000 and no
    // sound), played only with +0x7D
    zd_HitReaction r;
    r.level = 2;
    r.dead = dead;
    owner_->hitAction(paf_, r);
    if (animate_ && r.generic != -1) playGeneric(r.generic, genericB1_, false);  // 0x1000EC20

    // The voices, each into a list of its own (0x1000D3F0), not followed after
    if (dead) {
        zd_SoundInstanceList voice{{0}, 0};
        owner_->playSound(0x23, voice, -1, -1, 1);  // 35 ONO_DIE (kit 1, the voice)
        return;
    }

    const u32 t = paf_.type;
    i32 item = 0x1E;  // 30 ONO_ISHIT_GEN
    if (t & 0x1000) {
        item = 0x1D;  // 29 (explosions)
    } else if (t & 0x200) {
        item = 0x27;  // 39 (burns)
    } else if (t & 0x10000) {
        item = 0x28;  // 40 (blinding)
    } else {
        // The effects kit's (kit 0) item 30, or 78 for type 0x400000 (a fall)
        zd_SoundInstanceList effect{{0}, 0};
        owner_->playSound((t & 0x400000) ? 0x4E : 0x1E, effect, -1, -1, 0);
    }

    zd_SoundInstanceList voice{{0}, 0};
    owner_->playSound(item, voice, -1, -1, 1);
}

}  // namespace rabbids
