#include "Rabbids/Entity/EntityCommand.h"

#include <cmath>

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Interfaces.h"

// The move command of a rabbids::Entity (EntityCommand.h says what it holds): the entity an object reference names
// (0x10259AE0), the parts' setters, the merge of a later submit into the command (0x10259C50) and the resolve into the
// steering's target (0x1025B300). The unit is built with -ffp-contract=off.
// Docs: docs/player.md, Movement and Interactions.

namespace Rabbids {

namespace {
// The component class of an entity's AI modifier: OBJ_MDFGet(object, 0x45, 0) (0x10259AE0), class 69 "AI" of the
// table's list
constexpr i64 kAiModifierClass = 0x45;

// A length (squared) at most this counts as none: no direction (0x10259CA0, 0x1025A630, 0x1025B300)
constexpr f32 kNearZeroLength = 1e-07f;
}  // namespace

Entity* entityOfRef(OBJRef* ref) {
    // 0x10259AE0: SCR_ObjRefResolve, OBJ_MDFGet(object, 0x45, 0), ai::EngineInterface vt+0x2C
    if (!ref) return nullptr;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* object = ai.SCR_ObjRefResolve(ref);
    if (!object) return nullptr;

    MDF* modifier = ai.OBJ_MDFGet(object, kAiModifierClass, 0);

    return modifier ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(modifier)) : nullptr;
}

namespace {
bool nonNull(Gear::Vec3 v) {
    return kNearZeroLength < std::fabs(v.x) || kNearZeroLength < std::fabs(v.y) || kNearZeroLength < std::fabs(v.z);
}

Gear::Vec3 normalized(Gear::Vec3 v) {
    const f32 inverseLength = 1.0f / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);

    return {inverseLength * v.x, inverseLength * v.y, inverseLength * v.z};
}

void mergeSpeed(CommandSpeed& to, const CommandSpeed& from) {
    // 0x10259A60's switch (a part of type −1 leaves the other's)
    switch (from.type) {
        case CommandSpeed::kZero:
            to.type = CommandSpeed::kZero;
            break;
        case CommandSpeed::kValue:
            to.type = CommandSpeed::kValue;
            to.value = from.value;
            break;
        case CommandSpeed::kFactor:
            to.type = CommandSpeed::kFactor;
            to.factor = from.factor;
            break;
        default:
            break;
    }
}

void mergeOrientation(CommandOrientation& to, const CommandOrientation& from) {
    // 0x10259CA0
    switch (from.type) {
        case CommandOrientation::kDefault:
            to.type = CommandOrientation::kDefault;
            break;
        case CommandOrientation::kDirection:
            to.type = CommandOrientation::kDirection;
            to.dir = from.dir;
            break;
        case CommandOrientation::kPoint:
            to.type = CommandOrientation::kPoint;
            to.point = from.point;
            break;
        case CommandOrientation::kEntity:
            // 0x10259C10, 0x1025A4E0
            to.entity(entityOfRef(from.entityRef));
            break;
        case CommandOrientation::kObject:
            // 0x1025A530
            to.object(g_AIFunctionTable->SCR_ObjRefResolve(from.objectRef));
            break;
        default:
            break;
    }

    to.up = from.up;
    to.exact = from.exact;
}
}  // namespace

void CommandSpeed::resolve(f32 maxSpeed) {
    // 0x1025AA20
    switch (type) {
        case kFactor:
            type = kValue;
            value = factor * maxSpeed;
            break;
        case kNone:
        case kZero:
            value = 0;
            type = kValue;
            break;
        default:
            break;
    }
}

void CommandOrientation::entity(const Entity* target) {
    // 0x1025A4E0
    type = kEntity;
    entityRef = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void CommandOrientation::object(OBJ* target) {
    // 0x1025A530
    type = kObject;
    objectRef = target ? g_AIFunctionTable->OBJ_ObjRefGet(target) : nullptr;
}

void CommandOrientation::resolve(Gear::Vec3 origin, Gear::Vec3 fallback, bool look) {
    // 0x1025A630
    switch (type) {
        case kNone:
        case kDefault:
            type = kDirection;
            dir = fallback;
            return;
        case kPoint: {
            const Gear::Vec3 toPoint{point.x - origin.x, point.y - origin.y, point.z - origin.z};
            const f32 lengthSquared = toPoint.x * toPoint.x + toPoint.y * toPoint.y + toPoint.z * toPoint.z;
            if (std::fabs(lengthSquared) <= kNearZeroLength) {
                dir = fallback;
            } else {
                const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);
                dir = {inverseLength * toPoint.x, inverseLength * toPoint.y, inverseLength * toPoint.z};
            }

            type = kDirection;
            return;
        }
        case kEntity:
        case kObject: {
            // The entity's object's position (a sight) or its eye (a look, vt+0x5C); without it
            // (1, 0, 0) (DAT_1035C0D0), normalised (the default when zero)
            Gear::Vec3 toTarget{1, 0, 0};
            if (type == kObject) {
                if (OBJ* target = g_AIFunctionTable->SCR_ObjRefResolve(objectRef)) toTarget = target->posGet() - origin;
            } else if (const Entity* targetEntity = entityOfRef(entityRef)) {
                const Gear::Vec3 focus = look ? targetEntity->eye() : targetEntity->object->posGet();
                toTarget = {focus.x - origin.x, focus.y - origin.y, focus.z - origin.z};
            }

            const f32 lengthSquared = toTarget.y * toTarget.y + toTarget.x * toTarget.x + toTarget.z * toTarget.z;
            if (std::fabs(lengthSquared) <= kNearZeroLength) {
                dir = fallback;
            } else {
                const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);
                dir = {inverseLength * toTarget.x, inverseLength * toTarget.y, inverseLength * toTarget.z};
            }

            type = kDirection;
            return;
        }
        default:
            return;
    }
}

void EntityCommand::goToEntity(const Entity* entity, f32 radius) {
    // 0x1025A380
    targetType = kTargetEntity;
    entityRef = entity ? g_AIFunctionTable->OBJ_ObjRefGet(entity->object) : nullptr;
    entityRadius = radius;
}

void EntityCommand::goToObject(OBJ* object, f32 radius) {
    // 0x1025A3D0
    targetType = kTargetObject;
    objectRef = object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr;
    objectRadius = radius;
}

Gear::Vec3 EntityCommand::targetPosition() const {
    // 0x10259B90
    if (targetType == kTargetGoTo) return targetPos;

    if (targetType == kTargetEntity) {
        if (const Entity* entity = targetEntity()) return entity->object->posGet();
    }

    if (targetType == kTargetObject) {
        if (OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(objectRef)) return object->posGet();
    }

    return {};
}

void EntityCommand::resolve(Gear::Vec3 pos, Gear::Vec3 sightDefault, Gear::Vec3 eye, Gear::Vec3 lookDefault,
                            f32 maxSpeed) {
    // 0x1025A5E0
    resolveTarget(pos, maxSpeed);
    sight.resolve(pos, sightDefault, false);
    look.resolve(eye, lookDefault, true);
}

void EntityCommand::merge(const EntityCommand& other) {
    // 0x10259C50 -> 0x10259D50 (the speed and the target), 0x10259CA0 twice
    mergeSpeed(speed, other.speed);

    switch (other.targetType) {
        case kTargetStay:
            targetType = kTargetStay;
            break;
        case kTargetGoTo:
            targetType = kTargetGoTo;
            targetPos = other.targetPos;
            targetRadius = other.targetRadius;
            targetSpeed = CommandSpeed{};
            mergeSpeed(targetSpeed, other.targetSpeed);

            break;
        case kTargetMove:
            targetType = kTargetMove;
            move = other.move;
            break;
        case kTargetEntity:
            // 0x100A09A0, 0x1025A380
            goToEntity(other.targetEntity(), other.entityRadius);
            break;
        case kTargetObject:
            goToObject(g_AIFunctionTable->SCR_ObjRefResolve(other.objectRef), other.objectRadius);
            break;
        default:
            break;
    }

    if (other.f50 != -1) f50 = other.f50;
    if (other.f54 != -1) f54 = other.f54;

    mergeOrientation(sight, other.sight);
    mergeOrientation(look, other.look);
    blend = other.blend;
    fC4 = other.fC4;
}

void EntityCommand::resolveTarget(Gear::Vec3 pos, f32 maxSpeed) {
    // 0x1025A840
    speed.resolve(maxSpeed);

    switch (targetType) {
        case kTargetGoTo:
            targetSpeed.resolve(maxSpeed);
            break;
        case kTargetMove:
            // A move: from the actor's position, at the cruise speed
            targetType = kTargetGoTo;
            targetRadius = 0;
            targetPos = {move.x + pos.x, move.y + pos.y, move.z + pos.z};
            targetSpeed.value = speed.value;
            targetSpeed.type = CommandSpeed::kValue;

            break;
        case kTargetNone:
        case kTargetStay:
            // Stay: where the actor is, arriving at 0
            targetType = kTargetGoTo;
            targetPos = pos;
            targetRadius = 0;
            targetSpeed.value = 0;
            targetSpeed.type = CommandSpeed::kValue;

            break;
        case kTargetEntity:
        case kTargetObject:
            // An entity: its object's position (zero when gone), its radius, arriving at 0
            targetPos = targetPosition();
            targetRadius = targetType == kTargetEntity ? entityRadius : objectRadius;
            targetType = kTargetGoTo;
            targetSpeed.value = 0;
            targetSpeed.type = CommandSpeed::kValue;

            break;
        default:
            break;
    }

    if (f50 == -1) f50 = 0;
    if (f54 == -1) f54 = 0;
}

SteeringTarget entityCommandResolve(const EntityCommand& command, const CommandContext& context) {
    // 0x1025B300: a copy of the command (0x1001CEB0) resolved (0x1025A5E0: the target from the
    // actor's position, the sight from it with the actor's sight by default, the look from the
    // eye with the puppet's look by default)
    EntityCommand resolved = command;
    resolved.resolveTarget(context.position, context.maxSpeed);
    resolved.sight.resolve(context.position, context.sight);
    resolved.look.resolve(context.eye, context.look, true);

    SteeringTarget target;  // 0x100909D0's defaults

    // The target, unless the puppet is already within its radius
    const Gear::Vec3 toPuppet{context.puppetPos.x - resolved.targetPos.x, context.puppetPos.y - resolved.targetPos.y,
                              context.puppetPos.z - resolved.targetPos.z};
    target.pos = resolved.targetRadius * resolved.targetRadius <=
                         (toPuppet.y * toPuppet.y + toPuppet.x * toPuppet.x) + toPuppet.z * toPuppet.z
                     ? resolved.targetPos
                     : context.puppetPos;
    target.speed = resolved.targetSpeed.value;  // +0x3C
    target.cruiseSpeed = resolved.speed.value;  // +0x40
    target.blend = resolved.blend;              // +0x44
    target.f48 = resolved.fC4;                  // +0x48
    target.dir = nonNull(resolved.sight.dir) ? normalized(resolved.sight.dir) : context.sight;
    target.up = nonNull(resolved.sight.up) ? normalized(resolved.sight.up) : context.up;
    target.look = nonNull(resolved.look.dir) ? normalized(resolved.look.dir) : target.dir;
    target.i4C = context.i14C;
    target.sightExact = resolved.sight.exact;  // +0x50 (the look's exact byte isn't passed on)

    // The actor's offset from where the puppet was, taken off (+0x50 0 or 2)
    if (resolved.f50 == 0 || resolved.f50 == 2) {
        target.delta = {context.position.x - context.puppetPos.x, context.position.y - context.puppetPos.y,
                        context.position.z - context.puppetPos.z};
    }

    target.pos = {target.pos.x - target.delta.x, target.pos.y - target.delta.y, target.pos.z - target.delta.z};

    return target;
}

}  // namespace Rabbids
