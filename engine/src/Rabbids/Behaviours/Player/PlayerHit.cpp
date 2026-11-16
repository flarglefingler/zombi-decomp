#include "Rabbids/Behaviours/Player/PlayerHit.h"

#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

// PlayerHit (source): the player's hit behaviours (see PlayerHit.h for what each one does).
//   BehaviourPlayerHit           (8)     the first-person hit: the damage, the voice and the effects sound
//   BehaviourPlayerHitThird      (7)     the same enter on the third-person puppet (inline in the header)
//   BehaviourPlayerHitExplosion  (0x57)  the hit enter, then a knock-back along the paf's direction
// Was: behaviour_player_hit.cpp, behaviour_player_hit_explosion.cpp (folded together in wave 4; each part keeps its
// own comments, addresses and markers).

namespace Rabbids {

namespace {

// The paf's type bits the player's hit looks at
constexpr u32 kHitTypeExplosion = 0x1000;
constexpr u32 kHitTypeBurn = 0x200;
constexpr u32 kHitTypeBlinding = 0x10000;
constexpr u32 kHitTypeFall = 0x400000;

// Sound kits: the effects kit (rank 0) and the voice kit (rank 1)
constexpr i32 kEffectsKit = 0;
constexpr i32 kVoiceKit = 1;

// Voice items (kit 1)
constexpr i32 kVoiceDie = 0x23;             // 35 ONO_DIE, when the hit killed
constexpr i32 kVoiceIsHitGeneric = 0x1E;    // 30 ONO_ISHIT_GEN
constexpr i32 kVoiceIsHitExplosion = 0x1D;  // 29 (explosions)
constexpr i32 kVoiceIsHitBurn = 0x27;       // 39 (burns)
constexpr i32 kVoiceIsHitBlinding = 0x28;   // 40 (blinding)

// Effects items (kit 0)
constexpr i32 kEffectHit = 0x1E;      // item 30
constexpr i32 kEffectHitFall = 0x4E;  // item 78, for a fall

// The reaction's level the hit asks of the actor's hitAction (vt+0x140): the player's 0x100DF5C0 gives the generic
// 0x80000 and no sound
constexpr i32 kPlayerReactionLevel = 2;

// The steering's maximum speed during the knock-back's frames (its +0x240)
constexpr f32 kKnockbackMaxSpeed = 20.0f;

}  // namespace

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
    HitReaction reaction;
    reaction.level = kPlayerReactionLevel;
    reaction.dead = dead;
    owner_->hitAction(paf_, reaction);
    if (animate_ && reaction.generic != -1) playGeneric(reaction.generic, genericB1_, false);  // 0x1000EC20

    // The voices, each into a list of its own (0x1000D3F0), not followed after
    if (dead) {
        SoundInstanceList voice{{0}, 0};
        owner_->playSound(kVoiceDie, voice, -1, -1, kVoiceKit);  // 35 ONO_DIE (kit 1, the voice)
        return;
    }

    const u32 hitType = paf_.type;
    i32 voiceItem = kVoiceIsHitGeneric;  // 30 ONO_ISHIT_GEN
    if (hitType & kHitTypeExplosion) {
        voiceItem = kVoiceIsHitExplosion;  // 29 (explosions)
    } else if (hitType & kHitTypeBurn) {
        voiceItem = kVoiceIsHitBurn;  // 39 (burns)
    } else if (hitType & kHitTypeBlinding) {
        voiceItem = kVoiceIsHitBlinding;  // 40 (blinding)
    } else {
        // The effects kit's (kit 0) item 30, or 78 for type 0x400000 (a fall)
        SoundInstanceList effect{{0}, 0};
        owner_->playSound((hitType & kHitTypeFall) ? kEffectHitFall : kEffectHit, effect, -1, -1, kEffectsKit);
    }

    SoundInstanceList voice{{0}, 0};
    owner_->playSound(voiceItem, voice, -1, -1, kVoiceKit);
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
        const HumanPuppet* puppet = actor_ ? actor_->puppet() : nullptr;
        reaction_ = puppet ? puppet->actions().action() : -1;
    }
}

i32 BehaviourPlayerHitExplosion::update(f32 dt, bool abort) {
    // 0x100FE330
#pragma clang fp contract(off)
    i32 result = kRunning;
    if (moveTime_ <= 0.0f) {
        // Done without the reaction, or once its action no longer plays (0x1025BE80)
        const HumanPuppet* puppet = actor_ ? actor_->puppet() : nullptr;
        if (!animate_ || !puppet || puppet->actions().notPlaying(reaction_)) result = kDone;
    } else {
        // The paf's direction, flat; zero: away from the sender (its object to the puppet's, the
        // actor's vt+0x94(0)), or backward when the player sent it (−its object's sight)
        f32 x = paf_.dir.x;
        f32 y = paf_.dir.y;
        if (std::fabs(x) <= 1e-07f && std::fabs(y) <= 1e-07f) {
            if (Entity* sender = paf_.sender.get()) {  // 0x1025C1C0
                if (sender == owner_) {
                    const Gear::Vec3 sight = owner_->object->sightGet();  // vt+0x2C
                    x = -sight.x;
                    y = -sight.y;
                } else {
                    const Gear::Vec3 from = sender->object->posGet();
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
            const f32 invLength = 1.0f / std::sqrt(y * y + x * x);
            EntityCommand command;
            command.relativeMove({invLength * x, invLength * y, invLength * 0.0f});
            command.speed.value1(actor_ ? actor_->hitMoveSpeed(moveTime_) : 0.0f);
            if (HumanPuppet* puppet = actor_ ? actor_->puppet() : nullptr) {
                puppet->steeringMutable().maxSpeedOverrideSet(kKnockbackMaxSpeed);
            }

            if (actor_) actor_->commandSubmit(command);
        }

        moveTime_ = moveTime_ - dt;
    }

    if (abort) result = kAborted;
    return result;
}

}  // namespace Rabbids
