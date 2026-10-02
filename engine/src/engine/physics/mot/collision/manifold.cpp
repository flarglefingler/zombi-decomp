#include "mot/collision/manifold.h"

#include <bit>
#include <cmath>

#include "mot/body.h"
#include "mot/rotation.h"
#include "mot/v4.h"

namespace mot {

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
    // 0x90FED0: the four points kept
    const u32 n = count;
    V4 sum{0, 0, 0, 0}, num{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        sum = sum + V4::from(c[i].pointA);
        num = num + V4::splat(1.0f);
    }
    const V4 centre = sum / num;
    const V4 normal = V4::from(c[0].normal);
    const V4 t = perpendicular(normal);
    const V4 u = (V4::splat(1.0f) / sqrt4(dot4(t, t))) * t;
    const Matrix3 turn = axisAngle(c[0].normal, std::bit_cast<f32>(0x3F2548D0u));  // 0.6456 rad
    const M34 rows{V4::from(turn.row[0]), V4::from(turn.row[1]), V4::from(turn.row[2])};
    const V4 dir = mulRows(rows, u);
    // The extremes along dir
    V4 lo = V4::splat(3.4028235e38f), hi = V4::splat(-3.4028235e38f);
    V4 loPoint{0, 0, 0, 0}, hiPoint{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        const V4 p = V4::from(c[i].pointA);
        const V4 proj = dot4(p - centre, dir);
        if (0.0f <= (lo - proj).x) {
            lo = proj;
            loPoint = p;
        }
        if (0.0f <= (proj - hi).x) {
            hi = proj;
            hiPoint = p;
        }
    }
    // The extremes along the line between them and across it
    const V4 e = loPoint - hiPoint;
    const V4 f = cross4(normal, e);
    f32 minE = 3.4028235e38f, maxE = -3.4028235e38f, minF = 3.4028235e38f, maxF = -3.4028235e38f;
    u32 pick[4] = {0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        const V4 d = V4::from(c[i].pointA) - centre;
        const f32 pe = dot3(d, e), pf = dot3(d, f);
        if (0.0f <= minE - pe) {
            minE = pe;
            pick[0] = i;
        }
        if (0.0f <= pe - maxE) {
            maxE = pe;
            pick[1] = i;
        }
        if (0.0f <= minF - pf) {
            minF = pf;
            pick[2] = i;
        }
        if (0.0f <= pf - maxF) {
            maxF = pf;
            pick[3] = i;
        }
    }
    // 0x909880: the four read, then written to the first slots
    const Contact kept[4] = {c[pick[0]], c[pick[1]], c[pick[2]], c[pick[3]]};
    for (u32 i = 0; i < 4; i++) c[i] = kept[i];
    count = 4;
}

}  // namespace mot
