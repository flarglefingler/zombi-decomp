#pragma once

#include "core/math.h"
#include "rabbids/steering.h"

// The move command of a rabbids::Entity (the actor's +0xC0, 0xC8 bytes; built by 0x1000CBA0 /
// 0x10259F00): what the behaviours ask the puppet for this frame, part by part (a speed, a target
// to go to or a move, a sight, a look). The actor resets it at the start of its update
// (0x1025B790 -> 0x10259F00), each behaviour that commands submits its own (0x1025B880, merged part
// by part: the later submit wins a part it sets, 0x10259C50), and the actor resolves it once, after
// every behaviour ran (0x1025B300), into the puppet's target (vt+0x110). docs/player.md, Movement
// and Interactions.
namespace rabbids {

// A speed part (+0x00, and the target's at +0x24; 0x10259A60 copies one): −1 none, 0 zero, 1 a
// value (+4), 2 a factor of the puppet's maximum speed (+8), 3 an entity's speed (+0xC).
struct zd_CommandSpeed {
    i32 type = -1;
    f32 value = 0;
    f32 factor = 0;
    void value1(f32 v) {  // 0x1025A590
        type = 1;
        value = v;
    }
    void factor2(f32 f) {  // 0x1025A5B0
        type = 2;
        factor = f;
    }
    // 0x1025AA20: resolved into a value (type 1) against the maximum speed. [I] Type 3 (an
    // entity's speed, its vt+0x6C) isn't used by the player's behaviours.
    void resolve(f32 maxSpeed);
};

// An orientation part (the sight +0x58, the look +0x8C; 0x10259F80 resets one): −1 / 0 the
// default, 1 a direction (+4), 2 a point to face (+0x10); 3 / 4 an object (not used here). Its up
// (+0x1C) and exact byte (+0x28) are copied by every merge (0x10259CA0).
struct zd_CommandOrientation {
    i32 type = -1;
    core::Vec3 dir;
    core::Vec3 point;
    core::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    bool exact = false;
    void direction(core::Vec3 d) {  // 0x1025A4C0
        type = 1;
        dir = d;
    }
    // 0x1025A630: resolved into a direction from `origin` (a point's direction, normalised; the
    // default for −1 / 0, or a zero one)
    void resolve(core::Vec3 origin, core::Vec3 fallback);
};

struct zd_EntityCommand {
    zd_CommandSpeed speed;          // +0x00: the cruise speed
    i32 targetType = -1;            // +0x10: −1 none, 0 stay, 1 go to, 2 a move, 3 / 4 an object
    core::Vec3 targetPos;           // +0x14
    f32 targetRadius = 0;           // +0x20: the arrival radius
    zd_CommandSpeed targetSpeed;    // +0x24: the speed to arrive at
    core::Vec3 move;                // +0x34: the relative move (type 2)
    i32 f50 = -1, f54 = -1;         // +0x50 / +0x54 (the walk and run set +0x50 = 2)
    zd_CommandOrientation sight;    // +0x58
    zd_CommandOrientation look;     // +0x8C
    f32 blend = 0;                  // +0xC0: the root motion's share of the steering's own (target +0x44)
    f32 fC4 = 0;                    // +0xC4

    // 0x10259F00
    void reset() { *this = zd_EntityCommand{}; }
    // 0x1025A5D0: stay (speed 0, target 0)
    void stay() {
        speed.type = 0;
        targetType = 0;
    }
    // 0x1025A360: a relative move (type 2)
    void relativeMove(core::Vec3 v) {
        targetType = 2;
        move = v;
    }
    // 0x1025A420: go to `pos` within `radius`, arriving at `arrive`
    void goTo(core::Vec3 pos, f32 radius, const zd_CommandSpeed& arrive) {
        targetType = 1;
        targetPos = pos;
        targetRadius = radius;
        targetSpeed = arrive;  // 0x10259A60
    }
    // 0x1025A460: go to `pos` within `radius`, arriving at speed `arriveValue`
    void goToValue(core::Vec3 pos, f32 radius, f32 arriveValue) {
        targetType = 1;
        targetPos = pos;
        targetRadius = radius;
        targetSpeed.type = 1;
        targetSpeed.value = arriveValue;
    }
    // 0x10259C50: `c` merged in (the later submit wins each part it sets)
    void merge(const zd_EntityCommand& c);
    // 0x1025A840: the speed and target parts resolved: the cruise and arrival speeds into values,
    // a move or no target into a go-to from `pos` (the actor's position), +0x50 / +0x54 to 0
    void resolveTarget(core::Vec3 pos, f32 maxSpeed);
};

// What 0x1025B300 needs from the actor and its puppet.
struct zd_CommandContext {
    f32 maxSpeed = 0;         // the actor's vt+0x64 (the puppet's vt+0xA4)
    core::Vec3 position;      // the actor object's position (vt+0x18)
    core::Vec3 sight, up;     // its Y and Z (vt+0x2C, vt+0x34)
    core::Vec3 eye;           // the actor's vt+0x5C (the puppet's cached CamProp1 position)
    core::Vec3 look;          // the puppet's look (vt+0xFC)
    core::Vec3 puppetPos;     // the actor's +0x188: the puppet's position at the last follow
    i32 i14C = -1;            // the actor's +0x14C
};

// 0x1025B300 (the follow mode +0x1A4 being 0): the command resolved into the puppet's target.
SteeringTarget zd_EntityCommandResolve(const zd_EntityCommand& command, const zd_CommandContext& ctx);

}  // namespace rabbids
