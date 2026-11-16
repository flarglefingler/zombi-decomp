#include "MotionLibrary/body_contacts.h"

#include "MotionLibrary/body.h"
#include "MotionLibrary/Collision/contact_record.h"

namespace LyN::MotionLibrary {

namespace {

// ((r1·l.y + r0·l.x) + r2·l.z) + t, component by component
Vec3 world(const Transform& f, Vec3 l) {
    return {((f.y.x * l.y + f.x.x * l.x) + f.z.x * l.z) + f.t.x, ((f.y.y * l.y + f.x.y * l.x) + f.z.y * l.z) + f.t.y,
            ((f.y.z * l.y + f.x.z * l.x) + f.z.z * l.z) + f.t.z};
}

}  // namespace

u32 bodyContacts(const Body& body, std::vector<BodyContact>& out) {
    u32 n = 0;
    for (const ContactRecord* r : body.records) {
        const bool flip = r->bodyA != &body;  // 0x8E71F0's last argument
        for (const ContactRecord::Slot& s : r->manifolds) {
            const Manifold& m = *s.manifold;
            for (u32 i = 0; i < m.count; i++) {
                const ManifoldPoint& p = m.points[i];
                BodyContact c;
                c.body = r->bodyA;
                c.other = r->bodyB;
                c.shape = p.shapeA;
                c.otherShape = p.shapeB;
                c.local = p.localA;
                c.otherLocal = p.localB;
                c.point = world(r->bodyA->transform(), p.localA);
                c.otherPoint = world(r->bodyB->transform(), p.localB);
                c.normal = p.normal;
                c.separation = p.separation;
                if (flip) {
                    std::swap(c.body, c.other);
                    std::swap(c.shape, c.otherShape);
                    std::swap(c.local, c.otherLocal);
                    std::swap(c.point, c.otherPoint);
                    c.normal = {-c.normal.x, -c.normal.y, -c.normal.z};
                }

                out.push_back(c);
                n++;
            }
        }
    }

    return n;
}

}  // namespace LyN::MotionLibrary
