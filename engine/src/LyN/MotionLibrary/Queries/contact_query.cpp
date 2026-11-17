#include "MotionLibrary/Queries/contact_query.h"

#include <algorithm>
#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/box_descriptor.h"
#include "MotionLibrary/Queries/contact_box.h"
#include "MotionLibrary/Queries/contact_shapes.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/MotWorld.h"

namespace LyN::MotionLibrary {

namespace {

// 0x90F2B0 / 0x8E1020 (its first test): the rules of the cast shape's entry against a body's proxy ORs
// or one of its entries, with the "same entity" test against the cast body's entity and the target
// proxy's "local only" bit (the second test, the materials', is in testBody)
bool rulesPass(const ContactQuery& q, const FilterMasks& other, const Entity* otherEntity, bool localOnly) {
    return collisionFilter(q.masks, other, q.entity == otherEntity, localOnly);
}

// [I] The broadphase's walk (0x913A60 with the rules filter, 0x90F2B0): the proxies whose ORs pass
// and whose box the cast's box, the segment from the centre along the direction for the length,
// meets (the tree's segment test isn't transcribed: docs/deviations.md T52)
std::vector<Body*> candidates(const World& world, const ContactQuery& q, Vec3 c, Vec3 dir, f32 length, Vec3 e) {
    const Vec3 end{c.x + dir.x * length, c.y + dir.y * length, c.z + dir.z * length};
    const Aabb box{{std::min(c.x, end.x), std::min(c.y, end.y), std::min(c.z, end.z)},
                   {std::max(c.x, end.x), std::max(c.y, end.y), std::max(c.z, end.z)}};
    std::vector<Body*> out;

    for (Body* b : world.broadPhase().proxies()) {
        const FilterMasks masks{b->proxy.group, b->proxy.rules, b->proxy.localGroup, b->proxy.localRules};
        if (!rulesPass(q, masks, b->entity(), b->proxy.flags & Proxy::LocalOnly)) continue;
        const Aabb& a = b->proxy.aabb;
        if (a.min.x > box.max.x + e.x || box.min.x - e.x > a.max.x || a.min.y > box.max.y + e.y ||
            box.min.y - e.y > a.max.y || a.min.z > box.max.z + e.z || box.min.z - e.z > a.max.z)
            continue;
        out.push_back(b);
    }

    return out;
}

// The shape's frame and the cast shape in it, then the contacts turned back into the world and
// appended as the CCD pass reads them (0x8D4CF0 -> 0x8DE890, 0x8D3DB0 -> 0x8DE410, then 0x8D9980)
struct Collector {
    std::vector<ContactHit>& hits;
    u32 maxHits;
    bool full() const { return hits.size() >= maxHits; }
};

void appendHits(Collector& out, Body& body, u32 entry, const Transform& f, std::vector<Contact>& contacts) {
    // The room left (maxHits − the count so far) cuts the shape's contacts
    const size_t room = out.maxHits - out.hits.size();
    if (contacts.size() > room) contacts.resize(room);
    for (const Contact& c : contacts) {
        ContactHit h;
        h.body = &body;
        h.entry = entry;
        h.point = f.apply(c.pointB);  // the 0x5C record's +0x18: the contact's second point
        const Vec3 n = f.rotate(c.normal);
        h.normal = {-n.x, -n.y, -n.z};  // +0x30
        h.depth = c.separation;         // +0x54
        out.hits.push_back(h);
    }
}

// 0x8D4CF0 / 0x8D3DB0: one candidate body
void testBody(const ContactQuery& q, Body& b, Collector& out, bool& go) {
    if (b.proxy.kind != Body::kStatic && b.proxy.kind != Body::kRigid) return;
    const std::vector<ShapeEntry>& entries = b.entries();
    std::vector<Contact> contacts;
    for (u32 i = 0; i < entries.size(); i++) {
        if (!go) break;
        const ShapeEntry& e = entries[i];
        if (!e.shape) continue;
        const FilterMasks masks{e.group, e.rules, e.localGroup, e.localRules};
        if (!rulesPass(q, masks, b.entity(), b.proxy.flags & Proxy::LocalOnly)) continue;

        // 0x8E1020's second test: the materials' own pair filter (its group and rules against the
        // cast shape's)
        if (q.material && !materialsMeet(*q.material, *e.shape->hitMaterial())) continue;
        const Transform f = e.transformIn(b.transform());
        contacts.clear();
        if (q.kind == ContactQuery::Kind::Sphere) {
            // 0x8E1C50: the centre and the direction into the shape's frame
            const SphereDescriptor& d = q.sphere;
            const Vec3 centre = f.rotateInverse(d.centre - f.t);
            const Vec3 dir = f.rotateInverse(d.dir);

            // the box about the new centre: centre -/+ the radius, its half extents max - (max + min) * 0.5
            const f32 r = d.radius;
            const Vec3 lo{centre.x - r, centre.y - r, centre.z - r}, hi{r + centre.x, centre.y + r, centre.z + r};
            const Vec3 ext{hi.x - (hi.x + lo.x) * 0.5f, hi.y - (hi.y + lo.y) * 0.5f, hi.z - (hi.z + lo.z) * 0.5f};

            contactsSphere(*e.shape, V4{centre.x, centre.y, centre.z, 0.0f}, d.radius,
                           CastMotion{V4{dir.x, dir.y, dir.z, 0.0f}, d.length, q.maxHits, centre, ext, q.material},
                           contacts);
        } else if (q.kind == ContactQuery::Kind::Box) {
            // 0x8E1690: the centre, the axes and the direction into the shape's frame, the box's box
            // again; 0x8DEE60: the five vectors with their w lanes cleared
            const BoxDescriptor d = boxDescriptorIn(q.box, f);
            const BoxCast cast{V4::from(d.x), V4::from(d.y), V4::from(d.z), V4::from(d.centre),
                               V4::from(d.halfExtents)};
            const Vec3 ext{d.boxMax.x - (d.boxMax.x + d.boxMin.x) * 0.5f, d.boxMax.y - (d.boxMax.y + d.boxMin.y) * 0.5f,
                           d.boxMax.z - (d.boxMax.z + d.boxMin.z) * 0.5f};

            contactsBox(*e.shape, cast, CastMotion{V4::from(d.dir), d.length, q.maxHits, d.centre, ext, q.material},
                        contacts);
        } else {
            // 0x8E19F0: the centre, the axis and the direction; 0x8DE410: the axis' ends
            const CapsuleDescriptor& d = q.capsule;
            const Vec3 centre = f.rotateInverse(d.centre - f.t);
            const Vec3 axis = f.rotateInverse(d.axis);
            const Vec3 dir = f.rotateInverse(d.dir);
            const f32 h = d.halfLength;
            const f32 ax = axis.x * h, ay = axis.y * h, az = axis.z * h;
            const f32 ex = std::fabs(h * axis.x) + d.radius, ey = std::fabs(axis.y * h) + d.radius,
                      ez = std::fabs(axis.z * h) + d.radius;
            const Vec3 lo{centre.x - ex, centre.y - ey, centre.z - ez}, hi{ex + centre.x, ey + centre.y, ez + centre.z};
            const Vec3 ext{hi.x - (hi.x + lo.x) * 0.5f, hi.y - (hi.y + lo.y) * 0.5f, hi.z - (hi.z + lo.z) * 0.5f};

            contactsCapsule(*e.shape, V4{centre.x - ax, centre.y - ay, centre.z - az, 0.0f},
                            V4{centre.x + ax, centre.y + ay, centre.z + az, 0.0f}, d.radius,
                            CastMotion{V4{dir.x, dir.y, dir.z, 0.0f}, d.length, q.maxHits, centre, ext, q.material},
                            contacts);
        }

        appendHits(out, b, i, f, contacts);
        go = !out.full();
    }
}

}  // namespace

std::vector<ContactHit> runContactQuery(const World& world, const ContactQuery& q) {
    std::vector<ContactHit> hits;
    Collector out{hits, q.maxHits};
    Vec3 centre, dir, extent;
    f32 length;

    if (q.kind == ContactQuery::Kind::Sphere) {
        const SphereDescriptor& d = q.sphere;
        centre = d.centre, dir = d.dir, length = d.length;
        extent = {(d.boxMax.x - d.boxMin.x) * 0.5f, (d.boxMax.y - d.boxMin.y) * 0.5f, (d.boxMax.z - d.boxMin.z) * 0.5f};
    } else if (q.kind == ContactQuery::Kind::Box) {
        const BoxDescriptor& d = q.box;
        centre = d.centre, dir = d.dir, length = d.length;
        extent = {(d.boxMax.x - d.boxMin.x) * 0.5f, (d.boxMax.y - d.boxMin.y) * 0.5f, (d.boxMax.z - d.boxMin.z) * 0.5f};
    } else {
        const CapsuleDescriptor& d = q.capsule;
        centre = d.centre, dir = d.dir, length = d.length;
        extent = {(d.boxMax.x - d.boxMin.x) * 0.5f, (d.boxMax.y - d.boxMin.y) * 0.5f, (d.boxMax.z - d.boxMin.z) * 0.5f};
    }

    bool go = true;
    for (Body* b : candidates(world, q, centre, dir, length, extent)) {
        if (!go) break;
        testBody(q, *b, out, go);
    }

    return hits;
}

}  // namespace LyN::MotionLibrary
