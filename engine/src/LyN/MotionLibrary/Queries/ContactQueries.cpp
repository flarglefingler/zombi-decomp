#include "MotionLibrary/Queries/ContactQueries.h"

#include <algorithm>
#include <cmath>
#include <bit>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Queries/ContactMeshQueries.h"
#include "MotionLibrary/Collision/CollideConvex.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

// ContactQueries (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   contact_query.cpp                 (no class of its own)
//   contact_box.cpp                   (no class of its own)
//   contact_round.cpp                 (no class of its own)
//   contact_shapes.cpp                (no class of its own)
//   box_descriptor.cpp                (no class of its own)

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

namespace {

constexpr f32 kLowest = -3.4028235e38f;  // 0xCB28F0

// The corners' signs (0xD25180, 0xCB2800, 0xCB2810, 0xCB2830, 0xCB2850, 0xCB2840, 0xCB2820, 0xCB2860)
const V4 kCorners[8] = {{1, 1, 1, 0},   {-1, 1, 1, 0},  {1, -1, 1, 0},  {1, 1, -1, 0},
                        {1, -1, -1, 0}, {-1, 1, -1, 0}, {-1, -1, 1, 0}, {-1, -1, -1, 0}};

// The edges' corners (0xCB2750)
const u32 kEdges[12][2] = {{0, 1}, {0, 2}, {0, 3}, {7, 6}, {7, 5}, {7, 4},
                           {1, 5}, {1, 6}, {2, 4}, {2, 6}, {3, 4}, {3, 5}};

}  // namespace

u32 silhouetteEdges(const BoxCast& box, V4 n, BoxEdge out[12]) {
    V4 corner[8];

    // The two largest products with n (the first of equals), tracked as the loop does: a corner above
    // the largest becomes it and the old largest the second; else a corner above the second replaces it
    f32 best = kLowest, second = kLowest;
    u32 bestIndex = 0, secondIndex = 0;
    for (u32 i = 0; i < 8; i++) {
        const V4 t = kCorners[i] * box.halfExtents;
        const V4 rotated = box.z * t.zzzz() + (box.y * t.yyyy() + box.x * t.xxxx());
        const f32 along = (n * rotated).hsumYXZ();

        corner[i] = rotated + box.centre;
        const bool aboveBest = best < along;
        const bool aboveSecond = second < along;
        if (aboveBest) {
            second = best;
            secondIndex = bestIndex;
            best = along;
            bestIndex = i;
        } else if (aboveSecond) {
            second = along;
            secondIndex = i;
        }
    }

    u32 count = 0;
    for (const auto& e : kEdges) {
        // (a − second)(b − second)(a − best)(b − best) ≠ 0 in 32-bit arithmetic
        const i32 product = (i32(e[0]) - i32(secondIndex)) * (i32(e[1]) - i32(secondIndex)) *
                            (i32(e[0]) - i32(bestIndex)) * (i32(e[1]) - i32(bestIndex));
        if (product == 0) continue;
        out[count++] = {corner[e[0]], corner[e[1]]};
    }

    return count;
}

size_t boxAgainstFace(const CastMotion& motion, const BoxCast& box, V4 normal, const V4* sides, u32 count, V4 plane,
                      f32 radius, std::vector<Contact>& out) {
    BoxEdge edges[12];
    const u32 n = silhouetteEdges(box, normal, edges);
    for (u32 i = 0; i < n; i++) {
        segmentAgainstFace(motion, edges[i].p0, edges[i].p1, sides, count, plane, radius, out);
        if (out.size() == motion.maxHits) break;
    }

    return out.size();
}

u32 roundContact(const GjkResult& g, f32 rA, f32 rB, Contact& out) {
    // The radii are splats, as is the distance: the three lanes the test reads (MOVMSKPS & 7) agree
    const V4 gap = (g.distance - V4::splat(rB)) - V4::splat(rA);
    constexpr f32 kApart = 1e-05f;  // 0x3727C5AC
    if (!(kApart < gap.x && kApart < gap.y && kApart < gap.z)) return 0;
    const V4 dir = (g.onA - g.onB) / g.distance;
    const V4 a = V4::splat(rB) * dir + g.onB;
    const V4 b = V4::splat(rA) * (-dir) + g.onA;

    out.separation = gap.x;
    out.normal = {dir.x, dir.y, dir.z};
    out.pointA = {a.x, a.y, a.z};
    out.pointB = {b.x, b.y, b.z};

    return 1;
}

namespace {

// A capsule target as the GJK's A side: its axis from (0, h, 0) to (0, −h, 0) (0x8BAED0, 0x8BAFE0)
Gjk::SegmentSide axisOf(const ShapeCapsule& c) {
    return {V4{0.0f, c.halfLength, 0.0f, 0.0f}, V4{0.0f, -c.halfLength, 0.0f, 0.0f}};
}

// 0x8CC470: the hull's face that lies nearest above the point, among those the point is above (the
// least n.p - d above 0, the first of equals; none when the point is inside the hull)
bool nearestFaceAbove(const ShapeConvex& hull, V4 p, u32& face) {
    const Polytope& poly = hull.polytope();
    f32 best = std::bit_cast<f32>(0x7F7FFFFFu);
    bool found = false;

    for (u32 i = 0; i < poly.faceCount; i++) {
        const V4 n = V4::from(poly.faces[i].normal);
        const V4 prod = n * p;
        const f32 dist = ((prod.y + prod.x) + prod.z) - poly.faces[i].offset;

        if (!(0.0f < dist)) continue;
        if (dist < best) {
            best = dist;
            face = i;
            found = true;
        }
    }

    return found;
}

// The face as the polytope routines take it: its plane and its sides' planes in the hull's own frame
struct HullFace {
    V4 plane;
    std::vector<V4> sides;
};

HullFace hullFaceOf(const ShapeConvex& hull, u32 face) {
    const PolytopeFace& pf = hull.polytope().faces[face];
    HullFace f;
    f.plane = {pf.normal.x, pf.normal.y, pf.normal.z, pf.offset};
    for (const ClipPlane& c : hullFaceSidePlanes(hull, face, Frame{})) f.sides.push_back({c.n.x, c.n.y, c.n.z, c.d});

    return f;
}

}  // namespace

void contactsSphere(const Shape& target, V4 centre, f32 radius, const CastMotion& motion, std::vector<Contact>& out) {
    (void)motion;
    const Gjk::PointSide b{centre};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7010 -> 0x8BC7A0 (the distance 0x8A3760)
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, radius, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BAED0 -> 0x8BD5D0 (0x8AF150)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, radius, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BA990: the face of the box under the centre and the ray against it
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const BoxFace face = boxFace(centre, he);

            sphereAgainstFace(motion, centre, face.sides, face.count, boxFacePlane(face.normal, he), radius, out);
            return;
        }
        case Shape::kConvex: {  // 0x8BB330: the nearest face above the centre and the ray against it
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, centre, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            sphereAgainstFace(motion, centre, f.sides.data(), u32(f.sides.size()), f.plane, radius, out);

            return;
        }
        case Shape::kTriMesh:  // 0x8C1E70
            contactsSphereMesh(static_cast<const ShapeMesh&>(target), centre, radius, motion, out);
            return;
        default:
            return;  // (a heightfield, 0x8BDC90, has no shape in the data)
    }
}

void contactsCapsule(const Shape& target, V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                     std::vector<Contact>& out) {
    (void)motion;
    const Gjk::SegmentSide b{p0, p1};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7070 -> 0x8BCD50 (0x8A81A0)
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, radius, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BAFE0 -> 0x8BD040 (0x8AA580)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, radius, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BAB70: the face under the axis' middle, the axis clipped to it; failing
                            // that the GJK distance of the box and the axis (0x8BBD50, 0x899D40)
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const V4 mid = (p0 + p1) / V4::splat(2.0f);
            const BoxFace face = boxFace(mid, he);

            if (segmentAgainstFace(motion, p0, p1, face.sides, face.count, boxFacePlane(face.normal, he), radius, out))
                return;
            const V4 seg[2] = {p0, p1};
            if (roundContact(gjkBoxSegment(Frame{}, he, seg, 16), 0.0f, radius, c)) out.push_back(c);

            return;
        }
        case Shape::kConvex: {  // 0x8BB500: the nearest face above the axis' middle, the axis clipped to it;
            // failing that the GJK distance of the hull and the axis (0x8BC4D0, 0x8A1220)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            const V4 mid = (p0 + p1) / V4::splat(2.0f);
            u32 face;

            if (!nearestFaceAbove(hull, mid, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            if (segmentAgainstFace(motion, p0, p1, f.sides.data(), u32(f.sides.size()), f.plane, radius, out)) return;
            const V4 seg[2] = {p0, p1};
            if (roundContact(gjkHullSegment(Frame{}, hull, seg, 16), 0.0f, radius, c)) out.push_back(c);

            return;
        }
        case Shape::kTriMesh:  // 0x8C22E0
            contactsCapsuleMesh(static_cast<const ShapeMesh&>(target), p0, p1, radius, motion, out);
            return;
        default:
            return;
    }
}

void contactsBox(const Shape& target, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    // The box is the GJK's B side: its axes as a frame at the centre, its half extents
    const Gjk::BoxSide b{Frame{box.x, box.y, box.z, box.centre}, box.halfExtents};
    Contact c;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C6FB0 -> 0x8BCA60 (the distance 0x8A5AB0), the cast's own radius 0
            const Gjk::PointSide a{V4{}};
            if (roundContact(Gjk::distance(a, b, 16), static_cast<const ShapeSphere&>(target).radius, 0.0f, c))
                out.push_back(c);
            return;
        }
        case Shape::kCapsule: {  // 0x8BADC0 -> 0x8BD300 (0x8ACA10)
            const auto& cap = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(cap), b, 16), cap.radius, 0.0f, c)) out.push_back(c);
            return;
        }
        case Shape::kBox: {  // 0x8BA730: the face of the target under the cast box's centre and the box's
            // silhouette edges against it; failing that the GJK distance of the two
            // (0x8BB890, 0x894C60)
            const Vec3 e = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 he{e.x, e.y, e.z, 0.0f};
            const BoxFace face = boxFace(box.centre, he);

            if (boxAgainstFace(motion, box, face.normal, face.sides, face.count, boxFacePlane(face.normal, he), 0.0f,
                               out) != 0)
                return;
            const Gjk::BoxSide a{Frame{}, he};
            if (roundContact(Gjk::distance(a, b, 16), 0.0f, 0.0f, c)) out.push_back(c);

            return;
        }
        case Shape::kConvex: {  // 0x8BB0F0: the nearest face above the box's centre and the silhouette
            // edges against it; failing that the GJK distance (0x8BC010, 0x89C490)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, box.centre, face)) return;
            const HullFace f = hullFaceOf(hull, face);
            if (boxAgainstFace(motion, box, f.plane.masked(), f.sides.data(), u32(f.sides.size()), f.plane, 0.0f,
                               out) != 0)
                return;
            const Gjk::HullSide a{Frame{}, &hull};
            if (roundContact(Gjk::distance(a, b, 16), 0.0f, 0.0f, c)) out.push_back(c);

            return;
        }
        case Shape::kTriMesh:  // 0x8C1A00
            contactsBoxMesh(static_cast<const ShapeMesh&>(target), box, motion, out);
            return;
        default:
            return;  // (a heightfield, 0x8BD8D0, has no shape in the data)
    }
}

namespace {

// 0x87CD10's tail (0x8E1690 ends with the same): the AABB from the axes, the centre and the half extents
void setAabb(BoxDescriptor& d) {
    const Vec3 ax = {std::fabs(d.x.x), std::fabs(d.x.y), std::fabs(d.x.z)};
    const Vec3 ay = {std::fabs(d.y.x), std::fabs(d.y.y), std::fabs(d.y.z)};
    const Vec3 az = {std::fabs(d.z.x), std::fabs(d.z.y), std::fabs(d.z.z)};
    const Vec3& he = d.halfExtents;

    // z + (x + y), each product |axis_j.i| · he_j
    const Vec3 e = {(az.x * he.z) + ((ax.x * he.x) + (ay.x * he.y)), (az.y * he.z) + ((ax.y * he.x) + (ay.y * he.y)),
                    (az.z * he.z) + ((ax.z * he.x) + (ay.z * he.y))};
    d.boxMin = {d.centre.x - e.x, d.centre.y - e.y, d.centre.z - e.z};
    d.boxMax = {d.centre.x + e.x, d.centre.y + e.y, d.centre.z + e.z};
}

}  // namespace

BoxDescriptor boxDescriptor(const Transform& frame, Vec3 halfExtents, Vec3 dir, f32 length) {
    BoxDescriptor d;
    d.dir = dir;
    d.length = length;
    d.x = frame.x;
    d.y = frame.y;
    d.z = frame.z;
    d.centre = frame.t;
    d.halfExtents = halfExtents;
    setAabb(d);

    return d;
}

BoxDescriptor boxDescriptorIn(const BoxDescriptor& d, const Transform& f) {
    // the inverse translation: each row of f dotted with f.t, negated
    const Vec3 ft = f.rotateInverse(f.t);
    const Vec3 back = {-ft.x, -ft.y, -ft.z};
    BoxDescriptor r;
    const Vec3 c = f.rotateInverse(d.centre);

    r.centre = {c.x + back.x, c.y + back.y, c.z + back.z};
    r.dir = f.rotateInverse(d.dir);
    r.length = d.length;
    r.x = f.rotateInverse(d.x);
    r.y = f.rotateInverse(d.y);
    r.z = f.rotateInverse(d.z);
    r.halfExtents = d.halfExtents;
    setAabb(r);

    return r;
}

}  // namespace LyN::MotionLibrary
