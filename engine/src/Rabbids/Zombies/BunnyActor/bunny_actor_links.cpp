// rabbids::BunnyActor's part in crossing the navigation links: the kit actions of each link type's
// steps, a step's early end and the door bash's rate. The path follower plays them
// (Rabbids/Behaviours/Zombies/behaviour_path_move.h). docs/gameplay/zombies.md 6.2.
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Puppet/puppet.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {
// The zombie kit's link actions (ZombieActionKit.ack): NAVLINK_Type1_UP_1M (+ var2..4), its
// Type6 1.25 m (+ var), Type1_FALL (+ var), Type1_RECEPT (+ var), NAVLINK_UP_1M / 1M25,
// NAVLINK_FALL (+ var2, var3), NAVLINK_RECEPT, NAVLINK_ENTER (+ var2, var3), DOOR_LOOP_1 / 2 / _END,
// and the crawl's drop (0x272..0x275)
constexpr i32 kClimbUp = 0x1EE, kClimbUp125 = 0x1F2, kClimbFall = 0x1F6, kClimbRecept = 0x1FA;
constexpr i32 kUp1m = 0x1FE, kFall = 0x200, kRecept = 0x203, kEnter = 0x204;
constexpr i32 kDoorLoop1 = 0x20F, kDoorLoop2 = 0x210, kDoorLoopEnd = 0x211;
constexpr i32 kLadderLike1 = 0x1EA, kLadderLike3 = 0x1EB;
}  // namespace

i32 BunnyActor::linkAction(i32 type, i32 sub) {
    // 0x10096F80
    if (type == 0x10 || type == 0x20) {
        if (sub == 1) return kLadderLike1;
        if (sub == 3) return kLadderLike3;
        return -1;
    }

    if (type == 0x200) {
        if (sub == 0) return kDoorLoop1;
        if (sub == 1) return kDoorLoop2;
        if (sub == 2) return kDoorLoopEnd;
        return -1;
    }

    if (type != 2 && type != 4 && type != 8 && type != 0x40 && type != 0x80) return -1;

    // 0x10097020
    switch (type) {
        case 2:
        case 0x40:
            // A window or a 1 m obstacle: up (a random variant of four, kept), fall, landing
            if (sub == 0) {
                linkVariant_ = randomRange(0, 4);  // 0x10046D90(0, 4)
                return linkVariant_ + (type == 0x40 ? kClimbUp125 : kClimbUp);
            }

            if (sub == 1) return linkVariant_ + kClimbFall;
            if (sub == 2) return linkVariant_ + kClimbRecept;
            return -1;
        case 4:
        case 0x80:
            // A climb of 1 m or 1.25 m, one step
            return sub == 0 ? (type == 0x80) + kUp1m : -1;
        case 8: {
            // A drop: crawling (category 4) its own three steps, else an enter, a fall and a landing
            if (sub == 0) linkVariant_ = puppet_ && puppet_->category(4) ? -1 : 0;
            if (linkVariant_ < 0) {
                if (sub == 0) return 0x275;
                if (sub == 1) return 0x272;
                if (sub == 2) {
                    // The landing: 0x273 (Spawn_Pipe_Roof_end_PRONE) with a leg missing (vt+0xA4,
                    // 0x10266E60), else 0x274
                    const bool leg = body() && body()->effects().legCut();
                    linkVariant_ = 0;

                    return 0x274 - (leg ? 1 : 0);
                }

                return -1;
            }

            if (sub == 0) {
                linkVariant_ = randomRange(0, 3);
                return linkVariant_ + kEnter;
            }

            if (sub == 1) return linkVariant_ + kFall;
            if (sub == 2) return kRecept;
            return -1;
        }
        default:
            return -1;
    }
}

bool BunnyActor::linkActionDone() {
    // 0x1009AF80 (its three arguments unread)
    if (!puppet_) return false;
    if (!(puppet_->customFlags() & 8)) return false;  // vt+0x118
    if (!puppet_->signal1008()) return false;         // +0x145

    return puppet_->onGround();                       // vt+0xCC -> vt+0x164
}

f32 BunnyActor::doorBreakRate() const {
    // 0x100967B0 reads the live +0xD25 flag. 0x102373B0 can turn it on for a
    // previous survivor after the original tuning has already been taken.
    return evolved_ ? m_Evolve_DoorBreakCoeff : 1.0f;
}

}  // namespace rabbids
