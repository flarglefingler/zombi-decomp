#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "rabbids/puppet/steering.h"

// The move command of a rabbids::Entity (the actor's +0xC0, 0xC8 bytes; built by 0x1000CBA0 /
// 0x10259F00): what the behaviours ask the puppet for this frame, part by part (a speed, a target
// to go to or a move, a sight, a look). The actor resets it at the start of its update
// (0x1025B790 -> 0x10259F00), each behaviour that commands submits its own (0x1025B880, merged part
// by part: the later submit wins a part it sets, 0x10259C50), and the actor resolves it once, after
// every behaviour ran (0x1025B300), into the puppet's target (vt+0x110). docs/player.md, Movement
// and Interactions.
namespace rabbids {

class Entity;

// 0x10259AE0 / 0x10259C10: the entity an object reference names (its first AI instance, OBJ_MDFGet
// class 0x45 index 0 through ai::EngineInterface vt+0x2C), null once the object is gone or without
// one that is a rabbids::Entity
Entity* zd_EntityOfRef(zd_OBJRef* ref);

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
// default, 1 a direction (+4), 2 a point to face (+0x10), 3 an entity (+0x2C, an object reference:
// its object's position for a sight, its eye, vt+0x5C, for a look); 4 an object (+0x30, not used
// here until a script supplies one). Its up (+0x1C) and exact byte (+0x28) are copied by every merge (0x10259CA0).
struct zd_CommandOrientation {
    i32 type = -1;
    core::Vec3 dir;
    core::Vec3 point;
    core::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    bool exact = false;
    zd_OBJRef* entityRef = nullptr;  // +0x2C
    zd_OBJRef* objectRef = nullptr;  // +0x30
    void object(zd_OBJ* target);     // 0x1025A530
    void direction(core::Vec3 d) {  // 0x1025A4C0
        type = 1;
        dir = d;
    }
    void face(core::Vec3 p) {  // 0x1025A570
        type = 2;
        point = p;
    }
    // 0x1025A4E0: an entity (its object's reference, OBJ_ObjRefGet; none without one)
    void entity(const Entity* e);
    // 0x1025A630: resolved into a direction from `origin` (a point's or the entity's direction,
    // normalised; the default for −1 / 0, or a zero one); `look` takes an entity's eye (vt+0x5C)
    // rather than its object's position
    void resolve(core::Vec3 origin, core::Vec3 fallback, bool look = false);
};

struct zd_EntityCommand {
    zd_CommandSpeed speed;          // +0x00: the cruise speed
    i32 targetType = -1;            // +0x10: −1 none, 0 stay, 1 go to, 2 a move, 3 an entity, 4 an object
    core::Vec3 targetPos;           // +0x14
    f32 targetRadius = 0;           // +0x20: the arrival radius
    zd_CommandSpeed targetSpeed;    // +0x24: the speed to arrive at
    core::Vec3 move;                // +0x34: the relative move (type 2)
    f32 entityRadius = 0;           // +0x40: an entity's arrival radius (type 3)
    zd_OBJRef* entityRef = nullptr; // +0x44: the entity's object reference (type 3)
    f32 objectRadius = 0;          // +0x48: an object's arrival radius (type 4)
    zd_OBJRef* objectRef = nullptr; // +0x4C
    i32 f50 = -1, f54 = -1;         // +0x50 / +0x54 (the walk and run set +0x50 = 2)
    zd_CommandOrientation sight;    // +0x58
    zd_CommandOrientation look;     // +0x8C
    f32 blend = 0;                  // +0xC0: the steering's share of the move against the root motion's (target +0x44)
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
    // 0x1025A380: go to an entity within `radius` (its object's reference; none without one)
    void goToEntity(const Entity* e, f32 radius);
    void goToObject(zd_OBJ* object, f32 radius);  // 0x1025A3D0
    // 0x10259AE0 on +0x40: the entity of a type 3 target, null when gone
    Entity* targetEntity() const { return zd_EntityOfRef(entityRef); }
    // 0x10259B90: the target's position: a go-to's point, an entity's object's position (zero when
    // gone or for the other types, DAT_1039A3B0)
    core::Vec3 targetPosition() const;
    // 0x10259BF0: the arrival radius (a go-to's, an entity's; 0 for the others)
    f32 radius() const { return targetType == 1 ? targetRadius : targetType == 3 ? entityRadius : 0.0f; }
    // 0x1025A5E0: the target resolved from `pos` (0x1025A840), the sight from `pos` with `sight` by
    // default, the look from `eye` with `look` by default (0x1025A630)
    void resolve(core::Vec3 pos, core::Vec3 sight, core::Vec3 eye, core::Vec3 look, f32 maxSpeed);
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
    i32 i14C = -1;            // the actor's +0x14C: its command's (+0xC0) look type (+0x8C)
};

// 0x1025B300 (the follow mode +0x1A4 being 0): the command resolved into the puppet's target.
SteeringTarget zd_EntityCommandResolve(const zd_EntityCommand& command, const zd_CommandContext& ctx);

}  // namespace rabbids
