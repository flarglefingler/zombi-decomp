#include "MotionLibrary/Collision/manifold.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/contact_reduction.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Math.h"

namespace LyN::MotionLibrary {

namespace {

// A world point in a body's frame: each row's product with p − T summed (y + x) + z (0x909600's
// transposed sums)
Vec3 toLocal(const Transform& t, Vec3 p) {
    const V4 d = V4::from(p) - V4::from(t.t);
    return {dot3(V4::from(t.x), d), dot3(V4::from(t.y), d), dot3(V4::from(t.z), d)};
}

}  // namespace

void Manifold::update(const Body& a, const Body& b, u16 shapeA, u16 shapeB, const Contact* contacts, u32 n) {
    // The old feature ids and impulses (an impulse only from a slot the old count covers)
    u32 oldFeature[4];
    f32 oldImpulse[4];
    for (u32 i = 0; i < 4; i++) {
        oldFeature[i] = points[i].featureId;
        oldImpulse[i] = i < count ? points[i].impulse : 0.0f;
    }

    const Transform& ta = a.transform();
    const Transform& tb = b.transform();
    for (u32 i = 0; i < n; i++) {
        const Contact& c = contacts[i];
        ManifoldPoint& p = points[i];
        p.normal = c.normal;
        p.separation = c.separation;
        p.localA = toLocal(ta, c.pointA);
        p.featureId = c.featureId;
        p.localB = toLocal(tb, c.pointB);
        p.key = c.key;
        p.shapeA = shapeA;
        p.shapeB = shapeB;
        p.rowSlot = 0;
        f32 impulse = 0.0f;
        if (c.featureId == oldFeature[3]) impulse = oldImpulse[3];
        if (c.featureId == oldFeature[2]) impulse = oldImpulse[2];
        if (c.featureId == oldFeature[1]) impulse = oldImpulse[1];
        if (c.featureId == oldFeature[0]) impulse = oldImpulse[0];
        p.impulse = impulse;
    }

    count = n;
}

void reduceContacts(Contact* c, u32& count) {
    // 0x909880 -> 0x90FED0: the contacts' points on A, the first contact's normal
    u32 pick[4];
    pickFour(count, [&](u32 i) { return c[i].pointA; }, c[0].normal, pick);

    // The four read, then written to the first slots
    const Contact kept[4] = {c[pick[0]], c[pick[1]], c[pick[2]], c[pick[3]]};
    for (u32 i = 0; i < 4; i++) c[i] = kept[i];
    count = 4;
}

}  // namespace LyN::MotionLibrary
