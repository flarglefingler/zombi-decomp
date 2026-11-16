#include "Rabbids/Behaviours/Player/PlayerHit.h"

#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

// PlayerHit (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerHit.cpp           (no class of its own)
//   PlayerHit.cpp (no class of its own)

namespace Rabbids {

void BehaviourPlayerHit::enter(bool resumed) {
    // 0x100F7450: first person, no reaction animation
    animate_ = false;
    hitEnter(resumed);
}

void BehaviourPlayerHit::hitEnter(bool resumed) {
    // 0x100F7240
    const bool wasAlive = owner_->healthOf(false) != 0.0f;  // 0x10255200(0)
    BehaviourHit::enter(resumed);                          // 0x10260620
    const bool dead = owner_->healthOf(false) == 0.0f;
    if (!wasAlive) return;

    // The reaction (vt+0x140 with level 2: the player's 0x100DF5C0 gives the generic 0x80000 and no
    // sound), played only with +0x7D
    HitReaction r;
    r.level = 2;
    r.dead = dead;
    owner_->hitAction(paf_, r);
    if (animate_ && r.generic != -1) playGeneric(r.generic, genericB1_, false);  // 0x1000EC20

    // The voices, each into a list of its own (0x1000D3F0), not followed after
    if (dead) {
        SoundInstanceList voice{{0}, 0};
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
        SoundInstanceList effect{{0}, 0};
        owner_->playSound((t & 0x400000) ? 0x4E : 0x1E, effect, -1, -1, 0);
    }

    SoundInstanceList voice{{0}, 0};
    owner_->playSound(item, voice, -1, -1, 1);
}

void BehaviourPlayerHitExplosion::enter(bool resumed) {
    // 0x100F73E0: the reaction's b1 (+0x7E), the player's hit enter (the reaction played: +0x7D
    // stays), then the knock-back's time (the actor's vt+0x12C, 0x100DF5E0) and the puppet's
    // action (+0xE8) when it plays the reaction
    genericB1_ = true;
    hitEnter(resumed);  // 0x100F7240
    moveTime_ = actor_ ? actor_->hitMoveTime() : 0.0f;
    reaction_ = -1;
    if (animate_) {
        const HumanPuppet* p = actor_ ? actor_->puppet() : nullptr;
        reaction_ = p ? p->actions().action() : -1;
    }
}

i32 BehaviourPlayerHitExplosion::update(f32 dt, bool abort) {
    // 0x100FE330
#pragma clang fp contract(off)
    i32 r = kRunning;
    if (moveTime_ <= 0.0f) {
        // Done without the reaction, or once its action no longer plays (0x1025BE80)
        const HumanPuppet* p = actor_ ? actor_->puppet() : nullptr;
        if (!animate_ || !p || p->actions().notPlaying(reaction_)) r = kDone;
    } else {
        // The paf's direction, flat; zero: away from the sender (its object to the puppet's, the
        // actor's vt+0x94(0)), or backward when the player sent it (−its object's sight)
        f32 x = paf_.dir.x, y = paf_.dir.y;
        if (std::fabs(x) <= 1e-07f && std::fabs(y) <= 1e-07f) {
            if (Entity* s = paf_.sender.get()) {  // 0x1025C1C0
                if (s == owner_) {
                    const Gear::Vec3 sight = owner_->object->sightGet();  // vt+0x2C
                    x = -sight.x;
                    y = -sight.y;
                } else {
                    const Gear::Vec3 from = s->object->posGet();
                    const Puppet* first = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
                    const Gear::Vec3 to = first ? first->object->posGet() : Gear::Vec3{};

                    x = to.x - from.x;
                    y = to.y - from.y;
                }
            }
        }

        if (1e-07f < std::fabs(x) || 1e-07f < std::fabs(y)) {
            // A relative move along it (0x1025A360) at m_Hit_MoveAnim's speed for the time left
            // (0x100DF610, 0x1025A590), the steering's maximum 20 for the frame (its +0x240),
            // submitted (0x1025B880)
            const f32 k = 1.0f / std::sqrt(y * y + x * x);
            EntityCommand c;
            c.relativeMove({k * x, k * y, k * 0.0f});
            c.speed.value1(actor_ ? actor_->hitMoveSpeed(moveTime_) : 0.0f);
            if (HumanPuppet* p = actor_ ? actor_->puppet() : nullptr) p->steeringMutable().maxSpeedOverrideSet(20.0f);
            if (actor_) actor_->commandSubmit(c);
        }

        moveTime_ = moveTime_ - dt;
    }

    if (abort) r = kAborted;
    return r;
}

}  // namespace Rabbids
