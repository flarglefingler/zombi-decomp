#include "Motion/contact_report.h"

#include "Abi/Physics.h"
#include "MotionLibrary/body.h"
#include "MotionLibrary/body_contacts.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/physics.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Objects/GameObject.h"

namespace LyN::Motion {

ContactReport ContactReport::from(const LyN::MotionLibrary::BodyContact& c) {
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
    const Gear::Vec3 d{-normal.x, -normal.y, -normal.z};
    const Gear::Vec3 half{(d.x * length) * 0.5f, (d.y * length) * 0.5f, (d.z * length) * 0.5f};
    const Gear::Vec3 origin{otherPoint.x + half.x, otherPoint.y + half.y, otherPoint.z + half.z};
    const Gear::Vec3 delta{-d.x * length, -d.y * length, -d.z * length};
    physics::Ray* ray = q->rayNew();

    ray->set(&origin, &delta);
    ray->commit();
    physics::QueryParams* params = q->queryParamsNew();
    params->queryMaskSet(mask, 0);  // +0x10 / +0x14
    params->commit();
    physics::Result* result = q->castRayWorld(0, q->worldGet(0), ray, 1, params);  // 0x5CFDB0
    q->queriesRun(0);  // DAT_00DA7798 vt+0xFC(0)
    u32 surface = 0;
    if (result && result->countGet() != 0) surface = result->hitGet(0)->materialGet();  // vt+0xC
    q->resultRelease(result);
    q->queryParamsRelease(params);
    q->rayRelease(ray);

    return surface;
}

OBJ* ContactReport::otherObjectGet() const {
    // 0x7A0890: null without the other body (+0x3C)
    if (!other) return nullptr;
    const Modifier* m = other->entity().owner;
    return m ? m->owner() : nullptr;
}

}  // namespace LyN::Motion
