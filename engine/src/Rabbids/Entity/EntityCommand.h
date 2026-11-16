#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Puppet/Steering.h"

// The move command of a rabbids::Entity (the actor's +0xC0, 0xC8 bytes; built by 0x1000CBA0 /
// 0x10259F00): what the behaviours ask the puppet for this frame, part by part (a speed, a target
// to go to or a move, a sight, a look). The actor resets it at the start of its update
// (0x1025B790 -> 0x10259F00), each behaviour that commands submits its own (0x1025B880, merged part
// by part: the later submit wins a part it sets, 0x10259C50), and the actor resolves it once, after
// every behaviour ran (0x1025B300), into the puppet's target (vt+0x110). docs/player.md, Movement
// and Interactions.
//
// The file holds the command and its three parts (CommandSpeed, CommandOrientation, EntityCommand), the entity an
// object reference names (entityOfRef) and the resolve into a SteeringTarget (entityCommandResolve, with the
// CommandContext it needs from the actor).
namespace Rabbids {

class Entity;

// 0x10259AE0 / 0x10259C10: the entity an object reference names (its first AI instance, OBJ_MDFGet
// class 0x45 index 0 through ai::EngineInterface vt+0x2C), null once the object is gone or without
// one that is a rabbids::Entity
Entity* entityOfRef(OBJRef* ref);

// A speed part (+0x00, and the target's at +0x24; 0x10259A60 copies one): −1 none, 0 zero, 1 a
// value (+4), 2 a factor of the puppet's maximum speed (+8), 3 an entity's speed (+0xC).
struct CommandSpeed {
    // The values of `type` (3, an entity's speed, has no name: nothing here sets it)
    static constexpr i32 kNone = -1;
    static constexpr i32 kZero = 0;
    static constexpr i32 kValue = 1;
    static constexpr i32 kFactor = 2;

    i32 type = kNone;
    f32 value = 0;
    f32 factor = 0;
    void value1(f32 newValue) {  // 0x1025A590
        type = kValue;
        value = newValue;
    }

    void factor2(f32 newFactor) {  // 0x1025A5B0
        type = kFactor;
        factor = newFactor;
    }

    // 0x1025AA20: resolved into a value (type 1) against the maximum speed. [I] Type 3 (an
    // entity's speed, its vt+0x6C) isn't used by the player's behaviours.
    void resolve(f32 maxSpeed);
};

// An orientation part (the sight +0x58, the look +0x8C; 0x10259F80 resets one): −1 / 0 the
// default, 1 a direction (+4), 2 a point to face (+0x10), 3 an entity (+0x2C, an object reference:
// its object's position for a sight, its eye, vt+0x5C, for a look); 4 an object (+0x30, not used
// here until a script supplies one). Its up (+0x1C) and exact byte (+0x28) are copied by every merge (0x10259CA0).
struct CommandOrientation {
    // The values of `type` (−1 and 0 both mean the default)
    static constexpr i32 kNone = -1;
    static constexpr i32 kDefault = 0;
    static constexpr i32 kDirection = 1;
    static constexpr i32 kPoint = 2;
    static constexpr i32 kEntity = 3;
    static constexpr i32 kObject = 4;

    i32 type = kNone;
    Gear::Vec3 dir;
    Gear::Vec3 point;
    Gear::Vec3 up{0, 0, 1};  // DAT_1035C0E8
    bool exact = false;
    OBJRef* entityRef = nullptr;  // +0x2C
    OBJRef* objectRef = nullptr;  // +0x30
    void object(OBJ* target);     // 0x1025A530
    void direction(Gear::Vec3 newDir) {  // 0x1025A4C0
        type = kDirection;
        dir = newDir;
    }

    void face(Gear::Vec3 pointToFace) {  // 0x1025A570
        type = kPoint;
        point = pointToFace;
    }

    // 0x1025A4E0: an entity (its object's reference, OBJ_ObjRefGet; none without one)
    void entity(const Entity* target);

    // 0x1025A630: resolved into a direction from `origin` (a point's or the entity's direction,
    // normalised; the default for −1 / 0, or a zero one); `look` takes an entity's eye (vt+0x5C)
    // rather than its object's position
    void resolve(Gear::Vec3 origin, Gear::Vec3 fallback, bool look = false);
};

struct EntityCommand {
    // The values of `targetType`
    static constexpr i32 kTargetNone = -1;
    static constexpr i32 kTargetStay = 0;
    static constexpr i32 kTargetGoTo = 1;
    static constexpr i32 kTargetMove = 2;
    static constexpr i32 kTargetEntity = 3;
    static constexpr i32 kTargetObject = 4;

    CommandSpeed speed;            // +0x00: the cruise speed
    i32 targetType = kTargetNone;  // +0x10: −1 none, 0 stay, 1 go to, 2 a move, 3 an entity, 4 an object
    Gear::Vec3 targetPos;          // +0x14
    f32 targetRadius = 0;          // +0x20: the arrival radius
    CommandSpeed targetSpeed;      // +0x24: the speed to arrive at
    Gear::Vec3 move;               // +0x34: the relative move (type 2)
    f32 entityRadius = 0;          // +0x40: an entity's arrival radius (type 3)
    OBJRef* entityRef = nullptr;   // +0x44: the entity's object reference (type 3)
    f32 objectRadius = 0;          // +0x48: an object's arrival radius (type 4)
    OBJRef* objectRef = nullptr;   // +0x4C
    i32 f50 = -1;                  // +0x50 (the walk and run set +0x50 = 2)
    i32 f54 = -1;                  // +0x54
    CommandOrientation sight;      // +0x58
    CommandOrientation look;       // +0x8C
    f32 blend = 0;  // +0xC0: the steering's share of the move against the root motion's (target +0x44)
    f32 fC4 = 0;  // +0xC4

    // 0x10259F00
    void reset() { *this = EntityCommand{}; }

    // 0x1025A5D0: stay (speed 0, target 0)
    void stay() {
        speed.type = CommandSpeed::kZero;
        targetType = kTargetStay;
    }

    // 0x1025A360: a relative move (type 2)
    void relativeMove(Gear::Vec3 offset) {
        targetType = kTargetMove;
        move = offset;
    }

    // 0x1025A420: go to `pos` within `radius`, arriving at `arrive`
    void goTo(Gear::Vec3 pos, f32 radius, const CommandSpeed& arrive) {
        targetType = kTargetGoTo;
        targetPos = pos;
        targetRadius = radius;
        targetSpeed = arrive;  // 0x10259A60
    }

    // 0x1025A380: go to an entity within `radius` (its object's reference; none without one)
    void goToEntity(const Entity* entity, f32 radius);
    void goToObject(OBJ* object, f32 radius);  // 0x1025A3D0

    // 0x10259AE0 on +0x40: the entity of a type 3 target, null when gone
    Entity* targetEntity() const { return entityOfRef(entityRef); }

    // 0x10259B90: the target's position: a go-to's point, an entity's object's position (zero when
    // gone or for the other types, DAT_1039A3B0)
    Gear::Vec3 targetPosition() const;

    // 0x10259BF0: the arrival radius (a go-to's, an entity's; 0 for the others)
    f32 radius() const {
        if (targetType == kTargetGoTo) return targetRadius;
        if (targetType == kTargetEntity) return entityRadius;

        return 0.0f;
    }

    // 0x1025A5E0: the target resolved from `pos` (0x1025A840), the sight from `pos` with `sightDefault` by
    // default, the look from `eye` with `lookDefault` by default (0x1025A630)
    void resolve(Gear::Vec3 pos, Gear::Vec3 sightDefault, Gear::Vec3 eye, Gear::Vec3 lookDefault, f32 maxSpeed);

    // 0x1025A460: go to `pos` within `radius`, arriving at speed `arriveValue`
    void goToValue(Gear::Vec3 pos, f32 radius, f32 arriveValue) {
        targetType = kTargetGoTo;
        targetPos = pos;
        targetRadius = radius;
        targetSpeed.type = CommandSpeed::kValue;
        targetSpeed.value = arriveValue;
    }

    // 0x10259C50: `other` merged in (the later submit wins each part it sets)
    void merge(const EntityCommand& other);

    // 0x1025A840: the speed and target parts resolved: the cruise and arrival speeds into values,
    // a move or no target into a go-to from `pos` (the actor's position), +0x50 / +0x54 to 0
    void resolveTarget(Gear::Vec3 pos, f32 maxSpeed);
};

// What 0x1025B300 needs from the actor and its puppet.
struct CommandContext {
    f32 maxSpeed = 0;  // the actor's vt+0x64 (the puppet's vt+0xA4)
    Gear::Vec3 position;  // the actor object's position (vt+0x18)
    Gear::Vec3 sight;  // its Y (vt+0x2C)
    Gear::Vec3 up;  // its Z (vt+0x34)
    Gear::Vec3 eye;  // the actor's vt+0x5C (the puppet's cached CamProp1 position)
    Gear::Vec3 look;  // the puppet's look (vt+0xFC)
    Gear::Vec3 puppetPos;  // the actor's +0x188: the puppet's position at the last follow
    i32 i14C = -1;  // the actor's +0x14C: its command's (+0xC0) look type (+0x8C)
};

// 0x1025B300 (the follow mode +0x1A4 being 0): the command resolved into the puppet's target.
SteeringTarget entityCommandResolve(const EntityCommand& command, const CommandContext& context);

}  // namespace Rabbids
