#include "rabbids/entity/entity_command.h"

#include <cmath>

#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"

namespace rabbids {

Entity* zd_EntityOfRef(zd_OBJRef* ref) {
    // 0x10259AE0: SCR_ObjRefResolve, OBJ_MDFGet(object, 0x45, 0), ai::EngineInterface vt+0x2C
    if (!ref) return nullptr;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* o = ai.SCR_ObjRefResolve(ref);
    if (!o) return nullptr;
    zd_MDF* m = ai.OBJ_MDFGet(o, 0x45, 0);

    return m ? dynamic_cast<Entity*>(g_ai_EngineInterface->zd_ModelGet(m)) : nullptr;
}

namespace {
bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

core::Vec3 normalized(core::Vec3 v) {
    const f32 n = 1.0f / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
    return {n * v.x, n * v.y, n * v.z};
}

void mergeSpeed(zd_CommandSpeed& to, const zd_CommandSpeed& from) {
    // 0x10259A60's switch (a part of type −1 leaves the other's)
    switch (from.type) {
        case 0:
            to.type = 0;
            break;
        case 1:
            to.type = 1;
            to.value = from.value;
            break;
        case 2:
            to.type = 2;
            to.factor = from.factor;
            break;
        default:
            break;
    }
}

void mergeOrientation(zd_CommandOrientation& to, const zd_CommandOrientation& from) {
    // 0x10259CA0
    switch (from.type) {
        case 0:
            to.type = 0;
            break;
        case 1:
            to.type = 1;
            to.dir = from.dir;
            break;
        case 2:
            to.type = 2;
            to.point = from.point;
            break;
        case 3:
            to.entity(zd_EntityOfRef(from.entityRef));
            break;  // 0x10259C10, 0x1025A4E0
        case 4:
            to.object(g_AIFunctionTable->SCR_ObjRefResolve(from.objectRef));
            break;  // 0x1025A530
        default:
            break;
    }

    to.up = from.up;
    to.exact = from.exact;
}
}  // namespace

void zd_CommandSpeed::resolve(f32 maxSpeed) {
    // 0x1025AA20
    switch (type) {
        case 2:
            type = 1;
            value = factor * maxSpeed;
            break;
        case -1:
        case 0:
            value = 0;
            type = 1;
            break;
        default:
            break;
    }
}

void zd_CommandOrientation::entity(const Entity* e) {
    // 0x1025A4E0
    type = 3;
    entityRef = e ? g_AIFunctionTable->OBJ_ObjRefGet(e->object) : nullptr;
}

void zd_CommandOrientation::object(zd_OBJ* target) {
    // 0x1025A530
    type = 4;
    objectRef = target ? g_AIFunctionTable->OBJ_ObjRefGet(target) : nullptr;
}

void zd_CommandOrientation::resolve(core::Vec3 origin, core::Vec3 fallback, bool look) {
    // 0x1025A630
    switch (type) {
        case -1:
        case 0:
            type = 1;
            dir = fallback;
            return;
        case 2: {
            const core::Vec3 d{point.x - origin.x, point.y - origin.y, point.z - origin.z};
            const f32 l2 = d.x * d.x + d.y * d.y + d.z * d.z;
            if (std::fabs(l2) <= 1e-07f) {
                dir = fallback;
            } else {
                const f32 n = 1.0f / std::sqrt(l2);
                dir = {n * d.x, n * d.y, n * d.z};
            }

            type = 1;
            return;
        }
        case 3:
        case 4: {
            // The entity's object's position (a sight) or its eye (a look, vt+0x5C); without it
            // (1, 0, 0) (DAT_1035C0D0), normalised (the default when zero)
            core::Vec3 d{1, 0, 0};
            if (type == 4) {
                if (zd_OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(objectRef)) d = object->zd_PosGet() - origin;
            } else if (const Entity* e = zd_EntityOfRef(entityRef)) {
                const core::Vec3 p = look ? e->eye() : e->object->zd_PosGet();
                d = {p.x - origin.x, p.y - origin.y, p.z - origin.z};
            }

            const f32 l2 = d.y * d.y + d.x * d.x + d.z * d.z;
            if (std::fabs(l2) <= 1e-07f) {
                dir = fallback;
            } else {
                const f32 n = 1.0f / std::sqrt(l2);
                dir = {n * d.x, n * d.y, n * d.z};
            }

            type = 1;
            return;
        }
        default:
            return;
    }
}

void zd_EntityCommand::goToEntity(const Entity* e, f32 radius) {
    // 0x1025A380
    targetType = 3;
    entityRef = e ? g_AIFunctionTable->OBJ_ObjRefGet(e->object) : nullptr;
    entityRadius = radius;
}

void zd_EntityCommand::goToObject(zd_OBJ* object, f32 radius) {
    // 0x1025A3D0
    targetType = 4;
    objectRef = object ? g_AIFunctionTable->OBJ_ObjRefGet(object) : nullptr;
    objectRadius = radius;
}

core::Vec3 zd_EntityCommand::targetPosition() const {
    // 0x10259B90
    if (targetType == 1) return targetPos;
    if (targetType == 3)
        if (const Entity* e = targetEntity()) return e->object->zd_PosGet();
    if (targetType == 4)
        if (zd_OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(objectRef)) return object->zd_PosGet();

    return {};
}

void zd_EntityCommand::resolve(core::Vec3 pos, core::Vec3 sightDefault, core::Vec3 eye, core::Vec3 lookDefault,
                               f32 maxSpeed) {
    // 0x1025A5E0
    resolveTarget(pos, maxSpeed);
    sight.resolve(pos, sightDefault, false);
    look.resolve(eye, lookDefault, true);
}

void zd_EntityCommand::merge(const zd_EntityCommand& c) {
    // 0x10259C50 -> 0x10259D50 (the speed and the target), 0x10259CA0 twice
    mergeSpeed(speed, c.speed);
    switch (c.targetType) {
        case 0:
            targetType = 0;
            break;
        case 1:
            targetType = 1;
            targetPos = c.targetPos;
            targetRadius = c.targetRadius;
            targetSpeed = zd_CommandSpeed{};
            mergeSpeed(targetSpeed, c.targetSpeed);

            break;
        case 2:
            targetType = 2;
            move = c.move;
            break;
        case 3:
            goToEntity(c.targetEntity(), c.entityRadius);
            break;  // 0x100A09A0, 0x1025A380
        case 4:
            goToObject(g_AIFunctionTable->SCR_ObjRefResolve(c.objectRef), c.objectRadius);
            break;
        default:
            break;
    }

    if (c.f50 != -1) f50 = c.f50;
    if (c.f54 != -1) f54 = c.f54;
    mergeOrientation(sight, c.sight);
    mergeOrientation(look, c.look);
    blend = c.blend;
    fC4 = c.fC4;
}

void zd_EntityCommand::resolveTarget(core::Vec3 pos, f32 maxSpeed) {
    // 0x1025A840
    speed.resolve(maxSpeed);
    switch (targetType) {
        case 1:
            targetSpeed.resolve(maxSpeed);
            break;
        case 2:
            // A move: from the actor's position, at the cruise speed
            targetType = 1;
            targetRadius = 0;
            targetPos = {move.x + pos.x, move.y + pos.y, move.z + pos.z};
            targetSpeed.value = speed.value;
            targetSpeed.type = 1;

            break;
        case -1:
        case 0:
            // Stay: where the actor is, arriving at 0
            targetType = 1;
            targetPos = pos;
            targetRadius = 0;
            targetSpeed.value = 0;
            targetSpeed.type = 1;

            break;
        case 3:
        case 4:
            // An entity: its object's position (zero when gone), its radius, arriving at 0
            targetPos = targetPosition();
            targetRadius = targetType == 3 ? entityRadius : objectRadius;
            targetType = 1;
            targetSpeed.value = 0;
            targetSpeed.type = 1;

            break;
        default:
            break;
    }

    if (f50 == -1) f50 = 0;
    if (f54 == -1) f54 = 0;
}

SteeringTarget zd_EntityCommandResolve(const zd_EntityCommand& command, const zd_CommandContext& ctx) {
    // 0x1025B300: a copy of the command (0x1001CEB0) resolved (0x1025A5E0: the target from the
    // actor's position, the sight from it with the actor's sight by default, the look from the
    // eye with the puppet's look by default)
    zd_EntityCommand c = command;
    c.resolveTarget(ctx.position, ctx.maxSpeed);
    c.sight.resolve(ctx.position, ctx.sight);
    c.look.resolve(ctx.eye, ctx.look, true);
    SteeringTarget t;  // 0x100909D0's defaults

    // The target, unless the puppet is already within its radius
    const core::Vec3 d{ctx.puppetPos.x - c.targetPos.x, ctx.puppetPos.y - c.targetPos.y,
                       ctx.puppetPos.z - c.targetPos.z};
    t.pos = c.targetRadius * c.targetRadius <= (d.y * d.y + d.x * d.x) + d.z * d.z ? c.targetPos : ctx.puppetPos;
    t.speed = c.targetSpeed.value;  // +0x3C
    t.cruiseSpeed = c.speed.value;  // +0x40
    t.blend = c.blend;              // +0x44
    t.f48 = c.fC4;                  // +0x48
    t.dir = nonNull(c.sight.dir) ? normalized(c.sight.dir) : ctx.sight;
    t.up = nonNull(c.sight.up) ? normalized(c.sight.up) : ctx.up;
    t.look = nonNull(c.look.dir) ? normalized(c.look.dir) : t.dir;
    t.i4C = ctx.i14C;
    t.sightExact = c.sight.exact;  // +0x50 (the look's exact byte isn't passed on)

    // The actor's offset from where the puppet was, taken off (+0x50 0 or 2)
    if (c.f50 == 0 || c.f50 == 2)
        t.delta = {ctx.position.x - ctx.puppetPos.x, ctx.position.y - ctx.puppetPos.y,
                   ctx.position.z - ctx.puppetPos.z};
    t.pos = {t.pos.x - t.delta.x, t.pos.y - t.delta.y, t.pos.z - t.delta.z};

    return t;
}

}  // namespace rabbids
