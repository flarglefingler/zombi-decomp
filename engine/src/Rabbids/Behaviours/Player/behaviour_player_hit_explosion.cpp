#include "Rabbids/Behaviours/Player/behaviour_player_hit_explosion.h"

#include <cmath>

#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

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
                    const core::Vec3 sight = owner_->object->sightGet();  // vt+0x2C
                    x = -sight.x;
                    y = -sight.y;
                } else {
                    const core::Vec3 from = s->object->posGet();
                    const Puppet* first = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
                    const core::Vec3 to = first ? first->object->posGet() : core::Vec3{};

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

}  // namespace rabbids
