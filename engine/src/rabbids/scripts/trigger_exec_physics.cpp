// sharedLib::TriggerExec's execs on the physics bodies of the level's objects: a linear impulse (the
// Circus crowd's throws, docs/gameplay/flow/scripts.md 2).

#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

namespace {
// The SCR stock (0x1001EEA0): the pivot flag at +0, the shape at +4, the object at +0x28, the offset at
// +0x50 and the impulse at +0x5C
constexpr size_t kStockPivot = 0x00, kStockShape = 0x04, kStockObject = 0x28, kStockOffset = 0x50;
constexpr size_t kStockImpulse = 0x5C;
constexpr i64 kMotionModifier = 0x44;  // OBJ_MDFGet's class of the MOTION modifier

core::Vec3 stockVector(std::span<const u8> stock, size_t at) {
    return {stockFloat(stock, at), stockFloat(stock, at + 4), stockFloat(stock, at + 8)};
}
}  // namespace

i32 addLinearImpulse(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001B400 -> 0x1001EEA0, AddLinearImpulseParam (class 0x33635297: m_objImpulse +0,
    // m_useObjectPivot +8, m_offset +0xC, m_impulsion +0x18, m_shapeId +0x24); the SCR stock's fields, else the
    // trigger's struct; 0 without parameters. The object's MOTION modifier (class 0x44, rank 0) and
    // its body number m_shapeId (the entity's vt+0x28); a static body, or none, gives 0. Otherwise the
    // impulse is applied at a point (vt+0x34(impulse, point, 1, 1, 1): scaled as a shot's, the point
    // moved towards the centre of mass, the body woken): the point is the body's world centre of mass
    // (vt+0x5C) or, with m_useObjectPivot, the object's position, plus m_offset; and the impulse m_impulsion
    // goes through the object's matrix as 0x100247F0 does (its components along the matrix's axes).
    // 1 when applied.
    zd_OBJ* object = nullptr;
    bool useObjectPivot = false;
    core::Vec3 offset, impulsion;
    i32 shape = 0;

    if (const auto stock = methodStock(p); !stock.empty()) {
        object = stockObject(stock, kStockObject);
        useObjectPivot = stockWord(stock, kStockPivot) != 0;
        shape = i32(stockWord(stock, kStockShape));
        offset = stockVector(stock, kStockOffset);
        impulsion = stockVector(stock, kStockImpulse);
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        object = paramObject(*v, "m_objImpulse");
        const bool pivotBool = v->boolField("m_useObjectPivot").value_or(false);
        useObjectPivot = v->i32Field("m_useObjectPivot").value_or(pivotBool ? 1 : 0) != 0;
        shape = v->i32Field("m_shapeId").value_or(0);
        offset = v->vec3Field("m_offset").value_or(core::Vec3{});
        impulsion = v->vec3Field("m_impulsion").value_or(core::Vec3{});
    }

    if (!object || !g_physics_Interface) return 0;

    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(object, kMotionModifier, 0);
    if (!motion) return 0;
    physics::zd_Entity* entity = g_physics_Interface->zd_EntityGet(motion);

    // [I] The DLL indexes the entity's bodies without a check; a missing entity or shape is skipped here
    if (!entity || shape < 0 || u32(shape) >= entity->zd_BodyCountGet()) return 0;
    physics::zd_Body* body = entity->zd_BodyGet(u32(shape));
    if (!body || body->zd_StaticIs()) return 0;

    core::Vec3 point;
    if (useObjectPivot) {
        point = object->zd_PosGet();
    } else {
        body->zd_WorldCenterOfMassGet(&point);
    }

    point = point + offset;

    core::Mat4 frame;
    object->zd_MatrixGetM44(&frame);
    const core::Vec3 impulse = vecInFrame(frame, impulsion);  // 0x100247F0
    body->zd_ImpulseApplyAt(&impulse, &point, true, true, true);

    return 1;
}

}  // namespace exec

}  // namespace sharedLib
