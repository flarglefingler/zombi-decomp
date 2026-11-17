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

// ContactQueries (source): the contact queries the CCD pass casts, as one file in four parts.
//   1. runContactQuery: the broadphase's candidates for the cast, each body's shape entries tested in turn (the
//      cast shape is put into the shape's frame, its routine below is called, the contacts are turned back into the
//      world and appended as the 0x5C-byte records the CCD pass reads)
//   2. silhouetteEdges, boxAgainstFace: a cast box against a face of the target by the box's silhouette edges
//   3. roundContact, contactsSphere, contactsCapsule, contactsBox: the cast shape against one target shape, by the
//      target's type (sphere, capsule, box, convex hull, triangle mesh)
//   4. boxDescriptor, boxDescriptorIn: the box's descriptor (its axes, centre, half extents, cast and AABB)
// Was: contact_query.cpp, contact_box.cpp, contact_round.cpp, contact_shapes.cpp, box_descriptor.cpp.
// Specified in docs/formats/motion_library.md 7.1.

namespace LyN::MotionLibrary {

namespace {

// 0x90F2B0 / 0x8E1020 (its first test): the rules of the cast shape's entry against a body's proxy ORs
// or one of its entries, with the "same entity" test against the cast body's entity and the target
// proxy's "local only" bit (the second test, the materials', is in testBody)
bool rulesPass(const ContactQuery& query, const FilterMasks& other, const Entity* otherEntity, bool localOnly) {
    return collisionFilter(query.masks, other, query.entity == otherEntity, localOnly);
}

// [I] The broadphase's walk (0x913A60 with the rules filter, 0x90F2B0): the proxies whose ORs pass
// and whose box the cast's box, the segment from the centre along the direction for the length,
// meets (the tree's segment test isn't transcribed: docs/deviations.md T52)
std::vector<Body*> candidates(const World& world, const ContactQuery& query, Vec3 centre, Vec3 direction, f32 length,
                              Vec3 halfExtent) {
    const Vec3 end{centre.x + direction.x * length, centre.y + direction.y * length, centre.z + direction.z * length};
    const Aabb castBox{{std::min(centre.x, end.x), std::min(centre.y, end.y), std::min(centre.z, end.z)},
                       {std::max(centre.x, end.x), std::max(centre.y, end.y), std::max(centre.z, end.z)}};
    std::vector<Body*> result;

    for (Body* body : world.broadPhase().proxies()) {
        const FilterMasks masks{body->proxy.group, body->proxy.rules, body->proxy.localGroup, body->proxy.localRules};
        if (!rulesPass(query, masks, body->entity(), body->proxy.flags & Proxy::LocalOnly)) continue;

        const Aabb& proxyBox = body->proxy.aabb;
        if (proxyBox.min.x > castBox.max.x + halfExtent.x || castBox.min.x - halfExtent.x > proxyBox.max.x ||
            proxyBox.min.y > castBox.max.y + halfExtent.y || castBox.min.y - halfExtent.y > proxyBox.max.y ||
            proxyBox.min.z > castBox.max.z + halfExtent.z || castBox.min.z - halfExtent.z > proxyBox.max.z)
            continue;

        result.push_back(body);
    }

    return result;
}

// The shape's frame and the cast shape in it, then the contacts turned back into the world and
// appended as the CCD pass reads them (0x8D4CF0 -> 0x8DE890, 0x8D3DB0 -> 0x8DE410, then 0x8D9980)
struct Collector {
    std::vector<ContactHit>& hits;
    u32 maxHits;
    bool full() const { return hits.size() >= maxHits; }
};

void appendHits(Collector& collector, Body& body, u32 entry, const Transform& shapeFrame,
                std::vector<Contact>& contacts) {
    // The room left (maxHits − the count so far) cuts the shape's contacts
    const size_t room = collector.maxHits - collector.hits.size();
    if (contacts.size() > room) contacts.resize(room);

    for (const Contact& contact : contacts) {
        ContactHit hit;
        hit.body = &body;
        hit.entry = entry;
        hit.point = shapeFrame.apply(contact.pointB);  // the 0x5C record's +0x18: the contact's second point

        const Vec3 normal = shapeFrame.rotate(contact.normal);
        hit.normal = {-normal.x, -normal.y, -normal.z};  // +0x30
        hit.depth = contact.separation;                  // +0x54
        collector.hits.push_back(hit);
    }
}

// The half extents of a descriptor's box: (max − min) * 0.5 (the same fields of the three descriptors)
template <typename Descriptor>
Vec3 halfExtentOf(const Descriptor& descriptor) {
    return {(descriptor.boxMax.x - descriptor.boxMin.x) * 0.5f, (descriptor.boxMax.y - descriptor.boxMin.y) * 0.5f,
            (descriptor.boxMax.z - descriptor.boxMin.z) * 0.5f};
}

// 0x8D4CF0 / 0x8D3DB0: one candidate body
void testBody(const ContactQuery& query, Body& body, Collector& collector, bool& keepGoing) {
    if (body.proxy.kind != Body::kStatic && body.proxy.kind != Body::kRigid) return;

    const std::vector<ShapeEntry>& entries = body.entries();
    std::vector<Contact> contacts;
    for (u32 i = 0; i < entries.size(); i++) {
        if (!keepGoing) break;

        const ShapeEntry& entry = entries[i];
        if (!entry.shape) continue;

        const FilterMasks masks{entry.group, entry.rules, entry.localGroup, entry.localRules};
        if (!rulesPass(query, masks, body.entity(), body.proxy.flags & Proxy::LocalOnly)) continue;

        // 0x8E1020's second test: the materials' own pair filter (its group and rules against the
        // cast shape's)
        if (query.material && !materialsMeet(*query.material, *entry.shape->hitMaterial())) continue;

        const Transform shapeFrame = entry.transformIn(body.transform());
        contacts.clear();
        if (query.kind == ContactQuery::Kind::Sphere) {
            // 0x8E1C50: the centre and the direction into the shape's frame
            const SphereDescriptor& descriptor = query.sphere;
            const Vec3 centre = shapeFrame.rotateInverse(descriptor.centre - shapeFrame.t);
            const Vec3 direction = shapeFrame.rotateInverse(descriptor.dir);

            // the box about the new centre: centre -/+ the radius, its half extents max - (max + min) * 0.5
            const f32 radius = descriptor.radius;
            const Vec3 boxLow{centre.x - radius, centre.y - radius, centre.z - radius};
            const Vec3 boxHigh{radius + centre.x, centre.y + radius, centre.z + radius};
            const Vec3 halfExtent{boxHigh.x - (boxHigh.x + boxLow.x) * 0.5f, boxHigh.y - (boxHigh.y + boxLow.y) * 0.5f,
                                  boxHigh.z - (boxHigh.z + boxLow.z) * 0.5f};

            contactsSphere(*entry.shape, V4{centre.x, centre.y, centre.z, 0.0f}, descriptor.radius,
                           CastMotion{V4{direction.x, direction.y, direction.z, 0.0f}, descriptor.length, query.maxHits,
                                      centre, halfExtent, query.material},
                           contacts);
        } else if (query.kind == ContactQuery::Kind::Box) {
            // 0x8E1690: the centre, the axes and the direction into the shape's frame, the box's box
            // again; 0x8DEE60: the five vectors with their w lanes cleared
            const BoxDescriptor descriptor = boxDescriptorIn(query.box, shapeFrame);
            const BoxCast cast{V4::from(descriptor.x), V4::from(descriptor.y), V4::from(descriptor.z),
                               V4::from(descriptor.centre), V4::from(descriptor.halfExtents)};
            const Vec3 halfExtent{descriptor.boxMax.x - (descriptor.boxMax.x + descriptor.boxMin.x) * 0.5f,
                                  descriptor.boxMax.y - (descriptor.boxMax.y + descriptor.boxMin.y) * 0.5f,
                                  descriptor.boxMax.z - (descriptor.boxMax.z + descriptor.boxMin.z) * 0.5f};

            contactsBox(*entry.shape, cast,
                        CastMotion{V4::from(descriptor.dir), descriptor.length, query.maxHits, descriptor.centre,
                                   halfExtent, query.material},
                        contacts);
        } else {
            // 0x8E19F0: the centre, the axis and the direction; 0x8DE410: the axis' ends
            const CapsuleDescriptor& descriptor = query.capsule;
            const Vec3 centre = shapeFrame.rotateInverse(descriptor.centre - shapeFrame.t);
            const Vec3 axis = shapeFrame.rotateInverse(descriptor.axis);
            const Vec3 direction = shapeFrame.rotateInverse(descriptor.dir);

            // the axis scaled by the half length: from the centre to the axis' ends
            const f32 halfLength = descriptor.halfLength;
            const f32 axisX = axis.x * halfLength;
            const f32 axisY = axis.y * halfLength;
            const f32 axisZ = axis.z * halfLength;

            // the box about the capsule: |axis · half length| + the radius per component
            const f32 extentX = std::fabs(halfLength * axis.x) + descriptor.radius;
            const f32 extentY = std::fabs(axis.y * halfLength) + descriptor.radius;
            const f32 extentZ = std::fabs(axis.z * halfLength) + descriptor.radius;
            const Vec3 boxLow{centre.x - extentX, centre.y - extentY, centre.z - extentZ};
            const Vec3 boxHigh{extentX + centre.x, extentY + centre.y, extentZ + centre.z};
            const Vec3 halfExtent{boxHigh.x - (boxHigh.x + boxLow.x) * 0.5f, boxHigh.y - (boxHigh.y + boxLow.y) * 0.5f,
                                  boxHigh.z - (boxHigh.z + boxLow.z) * 0.5f};

            contactsCapsule(*entry.shape, V4{centre.x - axisX, centre.y - axisY, centre.z - axisZ, 0.0f},
                            V4{centre.x + axisX, centre.y + axisY, centre.z + axisZ, 0.0f}, descriptor.radius,
                            CastMotion{V4{direction.x, direction.y, direction.z, 0.0f}, descriptor.length,
                                       query.maxHits, centre, halfExtent, query.material},
                            contacts);
        }

        appendHits(collector, body, i, shapeFrame, contacts);
        keepGoing = !collector.full();
    }
}

}  // namespace

std::vector<ContactHit> runContactQuery(const World& world, const ContactQuery& query) {
    std::vector<ContactHit> hits;
    Collector collector{hits, query.maxHits};
    Vec3 castCentre;
    Vec3 castDirection;
    Vec3 castHalfExtent;
    f32 castLength;

    // The cast shape's centre, direction, length and the half extents of its box: the same fields of the three
    // descriptors
    if (query.kind == ContactQuery::Kind::Sphere) {
        const SphereDescriptor& descriptor = query.sphere;
        castCentre = descriptor.centre;
        castDirection = descriptor.dir;
        castLength = descriptor.length;
        castHalfExtent = halfExtentOf(descriptor);
    } else if (query.kind == ContactQuery::Kind::Box) {
        const BoxDescriptor& descriptor = query.box;
        castCentre = descriptor.centre;
        castDirection = descriptor.dir;
        castLength = descriptor.length;
        castHalfExtent = halfExtentOf(descriptor);
    } else {
        const CapsuleDescriptor& descriptor = query.capsule;
        castCentre = descriptor.centre;
        castDirection = descriptor.dir;
        castLength = descriptor.length;
        castHalfExtent = halfExtentOf(descriptor);
    }

    bool keepGoing = true;
    for (Body* body : candidates(world, query, castCentre, castDirection, castLength, castHalfExtent)) {
        if (!keepGoing) break;

        testBody(query, *body, collector, keepGoing);
    }

    return hits;
}

namespace {

constexpr f32 kLowest = -3.4028235e38f;  // 0xCB28F0

// The number of corners of a box
constexpr u32 kBoxCornerCount = 8;

// The corners' signs (0xD25180, 0xCB2800, 0xCB2810, 0xCB2830, 0xCB2850, 0xCB2840, 0xCB2820, 0xCB2860)
const V4 kCorners[kBoxCornerCount] = {{1, 1, 1, 0},   {-1, 1, 1, 0},  {1, -1, 1, 0},  {1, 1, -1, 0},
                                      {1, -1, -1, 0}, {-1, 1, -1, 0}, {-1, -1, 1, 0}, {-1, -1, -1, 0}};

// The edges' corners (0xCB2750): the indices into kCorners of each edge's two ends
const u32 kEdges[kBoxMaxSilhouetteEdges][2] = {{0, 1}, {0, 2}, {0, 3}, {7, 6}, {7, 5}, {7, 4},
                                               {1, 5}, {1, 6}, {2, 4}, {2, 6}, {3, 4}, {3, 5}};

}  // namespace

u32 silhouetteEdges(const BoxCast& box, V4 normal, BoxEdge out[kBoxMaxSilhouetteEdges]) {
    V4 corner[kBoxCornerCount];

    // The two largest products with the normal (the first of equals), tracked as the loop does: a corner above
    // the largest becomes it and the old largest the second; else a corner above the second replaces it
    f32 best = kLowest;
    f32 second = kLowest;
    u32 bestIndex = 0;
    u32 secondIndex = 0;

    for (u32 i = 0; i < kBoxCornerCount; i++) {
        const V4 t = kCorners[i] * box.halfExtents;
        const V4 rotated = box.z * t.zzzz() + (box.y * t.yyyy() + box.x * t.xxxx());
        const f32 along = (normal * rotated).hsumYXZ();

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
    for (const auto& edge : kEdges) {
        // (a − second)(b − second)(a − best)(b − best) ≠ 0 in 32-bit arithmetic, a and b being the edge's two
        // corners (edge[0], edge[1])
        const i32 product = (i32(edge[0]) - i32(secondIndex)) * (i32(edge[1]) - i32(secondIndex)) *
                            (i32(edge[0]) - i32(bestIndex)) * (i32(edge[1]) - i32(bestIndex));
        if (product == 0) continue;

        out[count++] = {corner[edge[0]], corner[edge[1]]};
    }

    return count;
}

size_t boxAgainstFace(const CastMotion& motion, const BoxCast& box, V4 normal, const V4* sides, u32 count, V4 plane,
                      f32 radius, std::vector<Contact>& out) {
    BoxEdge edges[kBoxMaxSilhouetteEdges];
    const u32 edgeCount = silhouetteEdges(box, normal, edges);
    for (u32 i = 0; i < edgeCount; i++) {
        segmentAgainstFace(motion, edges[i].p0, edges[i].p1, sides, count, plane, radius, out);
        if (out.size() == motion.maxHits) break;
    }

    return out.size();
}

namespace {

// The distance above which two round shapes are apart (0x3727C5AC: 1e−5)
constexpr f32 kApartDistance = 1e-05f;

}  // namespace

u32 roundContact(const GjkResult& gjk, f32 targetRadius, f32 castRadius, Contact& out) {
    // The radii are splats, as is the distance: the three lanes the test reads (MOVMSKPS & 7) agree
    const V4 gap = (gjk.distance - V4::splat(castRadius)) - V4::splat(targetRadius);
    if (!(kApartDistance < gap.x && kApartDistance < gap.y && kApartDistance < gap.z)) return 0;

    const V4 direction = (gjk.onA - gjk.onB) / gjk.distance;
    const V4 pointOnCast = V4::splat(castRadius) * direction + gjk.onB;
    const V4 pointOnTarget = V4::splat(targetRadius) * (-direction) + gjk.onA;

    out.separation = gap.x;
    out.normal = {direction.x, direction.y, direction.z};
    out.pointA = {pointOnCast.x, pointOnCast.y, pointOnCast.z};
    out.pointB = {pointOnTarget.x, pointOnTarget.y, pointOnTarget.z};

    return 1;
}

namespace {

// The start of the nearest-face search: FLT_MAX
constexpr f32 kFloatMax = std::bit_cast<f32>(0x7F7FFFFFu);

// A capsule target as the GJK's A side: its axis from (0, h, 0) to (0, −h, 0) (0x8BAED0, 0x8BAFE0)
Gjk::SegmentSide axisOf(const ShapeCapsule& capsule) {
    return {V4{0.0f, capsule.halfLength, 0.0f, 0.0f}, V4{0.0f, -capsule.halfLength, 0.0f, 0.0f}};
}

// 0x8CC470: the hull's face that lies nearest above the point, among those the point is above (the
// least n.p - d above 0, the first of equals; none when the point is inside the hull)
bool nearestFaceAbove(const ShapeConvex& hull, V4 point, u32& face) {
    const Polytope& polytope = hull.polytope();
    f32 nearest = kFloatMax;
    bool found = false;

    for (u32 i = 0; i < polytope.faceCount; i++) {
        const V4 faceNormal = V4::from(polytope.faces[i].normal);
        const V4 products = faceNormal * point;
        const f32 height = ((products.y + products.x) + products.z) - polytope.faces[i].offset;

        if (!(0.0f < height)) continue;

        if (height < nearest) {
            nearest = height;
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
    const PolytopeFace& polytopeFace = hull.polytope().faces[face];
    HullFace hullFace;
    hullFace.plane = {polytopeFace.normal.x, polytopeFace.normal.y, polytopeFace.normal.z, polytopeFace.offset};

    for (const ClipPlane& sidePlane : hullFaceSidePlanes(hull, face, Frame{})) {
        hullFace.sides.push_back({sidePlane.n.x, sidePlane.n.y, sidePlane.n.z, sidePlane.d});
    }

    return hullFace;
}

}  // namespace

// 0x8C6C60 mirrors one routine, so it stays whole (the module is built with -ffp-contract=off and a cut changes
// the helpers' inlining): the target's type picks the pair routine; the cast sphere is the GJK's B side
void contactsSphere(const Shape& target, V4 centre, f32 radius, const CastMotion& motion, std::vector<Contact>& out) {
    (void)motion;
    const Gjk::PointSide castSphere{centre};
    Contact contact;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7010 -> 0x8BC7A0 (the distance 0x8A3760)
            const Gjk::PointSide targetCentre{V4{}};
            if (roundContact(Gjk::distance(targetCentre, castSphere, kContactQueryGjkIterations),
                             static_cast<const ShapeSphere&>(target).radius, radius, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kCapsule: {  // 0x8BAED0 -> 0x8BD5D0 (0x8AF150)
            const auto& capsule = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(capsule), castSphere, kContactQueryGjkIterations), capsule.radius,
                             radius, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kBox: {  // 0x8BA990: the face of the box under the centre and the ray against it
            const Vec3 boxHalfExtent = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 halfExtents{boxHalfExtent.x, boxHalfExtent.y, boxHalfExtent.z, 0.0f};
            const BoxFace face = boxFace(centre, halfExtents);

            sphereAgainstFace(motion, centre, face.sides, face.count, boxFacePlane(face.normal, halfExtents), radius,
                              out);

            return;
        }
        case Shape::kConvex: {  // 0x8BB330: the nearest face above the centre and the ray against it
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, centre, face)) return;

            const HullFace hullFace = hullFaceOf(hull, face);
            sphereAgainstFace(motion, centre, hullFace.sides.data(), u32(hullFace.sides.size()), hullFace.plane, radius,
                              out);

            return;
        }
        case Shape::kTriMesh:  // 0x8C1E70
            contactsSphereMesh(static_cast<const ShapeMesh&>(target), centre, radius, motion, out);

            return;
        default:
            return;  // (a heightfield, 0x8BDC90, has no shape in the data)
    }
}

// 0x8C6EC0 mirrors one routine, so it stays whole (as contactsSphere): the cast capsule is the GJK's B side
void contactsCapsule(const Shape& target, V4 axisStart, V4 axisEnd, f32 radius, const CastMotion& motion,
                     std::vector<Contact>& out) {
    (void)motion;
    const Gjk::SegmentSide castCapsule{axisStart, axisEnd};
    Contact contact;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C7070 -> 0x8BCD50 (0x8A81A0)
            const Gjk::PointSide targetCentre{V4{}};
            if (roundContact(Gjk::distance(targetCentre, castCapsule, kContactQueryGjkIterations),
                             static_cast<const ShapeSphere&>(target).radius, radius, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kCapsule: {  // 0x8BAFE0 -> 0x8BD040 (0x8AA580)
            const auto& capsule = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(capsule), castCapsule, kContactQueryGjkIterations), capsule.radius,
                             radius, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kBox: {  // 0x8BAB70: the face under the axis' middle, the axis clipped to it; failing
                             // that the GJK distance of the box and the axis (0x8BBD50, 0x899D40)
            const Vec3 boxHalfExtent = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 halfExtents{boxHalfExtent.x, boxHalfExtent.y, boxHalfExtent.z, 0.0f};
            const V4 axisMiddle = (axisStart + axisEnd) / V4::splat(2.0f);
            const BoxFace face = boxFace(axisMiddle, halfExtents);

            if (segmentAgainstFace(motion, axisStart, axisEnd, face.sides, face.count,
                                   boxFacePlane(face.normal, halfExtents), radius, out))
                return;

            const V4 segment[2] = {axisStart, axisEnd};
            if (roundContact(gjkBoxSegment(Frame{}, halfExtents, segment, kContactQueryGjkIterations), 0.0f, radius,
                             contact))
                out.push_back(contact);

            return;
        }
        case Shape::kConvex: {  // 0x8BB500: the nearest face above the axis' middle, the axis clipped to it;
            // failing that the GJK distance of the hull and the axis (0x8BC4D0, 0x8A1220)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            const V4 axisMiddle = (axisStart + axisEnd) / V4::splat(2.0f);
            u32 face;

            if (!nearestFaceAbove(hull, axisMiddle, face)) return;

            const HullFace hullFace = hullFaceOf(hull, face);
            if (segmentAgainstFace(motion, axisStart, axisEnd, hullFace.sides.data(), u32(hullFace.sides.size()),
                                   hullFace.plane, radius, out))
                return;

            const V4 segment[2] = {axisStart, axisEnd};
            if (roundContact(gjkHullSegment(Frame{}, hull, segment, kContactQueryGjkIterations), 0.0f, radius, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kTriMesh:  // 0x8C22E0
            contactsCapsuleMesh(static_cast<const ShapeMesh&>(target), axisStart, axisEnd, radius, motion, out);

            return;
        default:
            return;
    }
}

// 0x8C6A00 mirrors one routine, so it stays whole (as contactsSphere): the cast box is the GJK's B side
void contactsBox(const Shape& target, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    // The box is the GJK's B side: its axes as a frame at the centre, its half extents
    const Gjk::BoxSide castBox{Frame{box.x, box.y, box.z, box.centre}, box.halfExtents};
    Contact contact;
    switch (target.type()) {
        case Shape::kSphere: {  // 0x8C6FB0 -> 0x8BCA60 (the distance 0x8A5AB0), the cast's own radius 0
            const Gjk::PointSide targetCentre{V4{}};
            if (roundContact(Gjk::distance(targetCentre, castBox, kContactQueryGjkIterations),
                             static_cast<const ShapeSphere&>(target).radius, 0.0f, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kCapsule: {  // 0x8BADC0 -> 0x8BD300 (0x8ACA10)
            const auto& capsule = static_cast<const ShapeCapsule&>(target);
            if (roundContact(Gjk::distance(axisOf(capsule), castBox, kContactQueryGjkIterations), capsule.radius, 0.0f,
                             contact))
                out.push_back(contact);

            return;
        }
        case Shape::kBox: {  // 0x8BA730: the face of the target under the cast box's centre and the box's
            // silhouette edges against it; failing that the GJK distance of the two
            // (0x8BB890, 0x894C60)
            const Vec3 boxHalfExtent = static_cast<const ShapeBox&>(target).halfExtents;
            const V4 halfExtents{boxHalfExtent.x, boxHalfExtent.y, boxHalfExtent.z, 0.0f};
            const BoxFace face = boxFace(box.centre, halfExtents);

            if (boxAgainstFace(motion, box, face.normal, face.sides, face.count, boxFacePlane(face.normal, halfExtents),
                               0.0f, out) != 0)
                return;

            const Gjk::BoxSide targetBox{Frame{}, halfExtents};
            if (roundContact(Gjk::distance(targetBox, castBox, kContactQueryGjkIterations), 0.0f, 0.0f, contact))
                out.push_back(contact);

            return;
        }
        case Shape::kConvex: {  // 0x8BB0F0: the nearest face above the box's centre and the silhouette
            // edges against it; failing that the GJK distance (0x8BC010, 0x89C490)
            const auto& hull = static_cast<const ShapeConvex&>(target);
            u32 face;
            if (!nearestFaceAbove(hull, box.centre, face)) return;

            const HullFace hullFace = hullFaceOf(hull, face);
            if (boxAgainstFace(motion, box, hullFace.plane.masked(), hullFace.sides.data(), u32(hullFace.sides.size()),
                               hullFace.plane, 0.0f, out) != 0)
                return;

            const Gjk::HullSide targetHull{Frame{}, &hull};
            if (roundContact(Gjk::distance(targetHull, castBox, kContactQueryGjkIterations), 0.0f, 0.0f, contact))
                out.push_back(contact);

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
void setAabb(BoxDescriptor& descriptor) {
    const Vec3 absX = {std::fabs(descriptor.x.x), std::fabs(descriptor.x.y), std::fabs(descriptor.x.z)};
    const Vec3 absY = {std::fabs(descriptor.y.x), std::fabs(descriptor.y.y), std::fabs(descriptor.y.z)};
    const Vec3 absZ = {std::fabs(descriptor.z.x), std::fabs(descriptor.z.y), std::fabs(descriptor.z.z)};
    const Vec3& halfExtents = descriptor.halfExtents;

    // z + (x + y), each product |axis_j.i| · he_j
    const Vec3 extent = {(absZ.x * halfExtents.z) + ((absX.x * halfExtents.x) + (absY.x * halfExtents.y)),
                         (absZ.y * halfExtents.z) + ((absX.y * halfExtents.x) + (absY.y * halfExtents.y)),
                         (absZ.z * halfExtents.z) + ((absX.z * halfExtents.x) + (absY.z * halfExtents.y))};

    descriptor.boxMin = {descriptor.centre.x - extent.x, descriptor.centre.y - extent.y,
                         descriptor.centre.z - extent.z};
    descriptor.boxMax = {descriptor.centre.x + extent.x, descriptor.centre.y + extent.y,
                         descriptor.centre.z + extent.z};
}

}  // namespace

BoxDescriptor boxDescriptor(const Transform& frame, Vec3 halfExtents, Vec3 dir, f32 length) {
    BoxDescriptor descriptor;
    descriptor.dir = dir;
    descriptor.length = length;
    descriptor.x = frame.x;
    descriptor.y = frame.y;
    descriptor.z = frame.z;
    descriptor.centre = frame.t;
    descriptor.halfExtents = halfExtents;
    setAabb(descriptor);

    return descriptor;
}

BoxDescriptor boxDescriptorIn(const BoxDescriptor& descriptor, const Transform& frame) {
    // the inverse translation: each row of the frame dotted with its t, negated
    const Vec3 frameTranslation = frame.rotateInverse(frame.t);
    const Vec3 back = {-frameTranslation.x, -frameTranslation.y, -frameTranslation.z};
    BoxDescriptor result;
    const Vec3 centreInFrame = frame.rotateInverse(descriptor.centre);

    result.centre = {centreInFrame.x + back.x, centreInFrame.y + back.y, centreInFrame.z + back.z};
    result.dir = frame.rotateInverse(descriptor.dir);
    result.length = descriptor.length;
    result.x = frame.rotateInverse(descriptor.x);
    result.y = frame.rotateInverse(descriptor.y);
    result.z = frame.rotateInverse(descriptor.z);
    result.halfExtents = descriptor.halfExtents;
    setAabb(result);

    return result;
}

}  // namespace LyN::MotionLibrary
