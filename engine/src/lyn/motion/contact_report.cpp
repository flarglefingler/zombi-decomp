#include "motion/contact_report.h"

#include "abi/physics.h"
#include "mot/body.h"
#include "mot/body_contacts.h"
#include "motion/mtn/modifier.h"
#include "motion/physics.h"
#include "motion/physics_body.h"
#include "motion/physics_entity.h"
#include "obj/game_object.h"

namespace motion {

ContactReport ContactReport::from(const mot::BodyContact& c) {
    // 0x7A0990: each body's wrapper (the library body's +0x14)
    ContactReport r;
    r.body = static_cast<PhysicsBody*>(c.body->userData);
    r.other = static_cast<PhysicsBody*>(c.other->userData);
    r.shape = c.shape;
    r.otherShape = c.otherShape;
    r.local = c.local;
    r.point = c.point;
    r.otherLocal = c.otherLocal;
    r.otherPoint = c.otherPoint;
    r.normal = c.normal;
    r.separation = c.separation;

    return r;
}

u32 ContactReport::surface(f32 length, u32 mask) const {
    // 0x7A06D0: 0x647B30(the other's point, −normal, length, mask, 0): the ray from point + d·(length
    // ·0.5) along −d (d = −normal) over `length`
    physics::Interface* q = Physics::instance() ? Physics::instance()->queries : nullptr;
    if (!q) return 0;
    const core::Vec3 d{-normal.x, -normal.y, -normal.z};
    const core::Vec3 half{(d.x * length) * 0.5f, (d.y * length) * 0.5f, (d.z * length) * 0.5f};
    const core::Vec3 origin{otherPoint.x + half.x, otherPoint.y + half.y, otherPoint.z + half.z};
    const core::Vec3 delta{-d.x * length, -d.y * length, -d.z * length};
    physics::zd_Ray* ray = q->zd_RayNew();

    ray->zd_Set(&origin, &delta);
    ray->zd_Commit();
    physics::zd_QueryParams* params = q->zd_QueryParamsNew();
    params->zd_QueryMaskSet(mask, 0);  // +0x10 / +0x14
    params->zd_Commit();
    physics::zd_Result* result = q->zd_CastRayWorld(0, q->zd_WorldGet(0), ray, 1, params);  // 0x5CFDB0
    q->zd_QueriesRun(0);  // DAT_00DA7798 vt+0xFC(0)
    u32 surface = 0;
    if (result && result->zd_CountGet() != 0) surface = result->zd_HitGet(0)->zd_MaterialGet();  // vt+0xC
    q->zd_ResultRelease(result);
    q->zd_QueryParamsRelease(params);
    q->zd_RayRelease(ray);

    return surface;
}

zd_OBJ* ContactReport::zd_OtherObjectGet() const {
    // 0x7A0890: null without the other body (+0x3C)
    if (!other) return nullptr;
    const Modifier* m = other->entity().owner;
    return m ? m->owner() : nullptr;
}

}  // namespace motion
