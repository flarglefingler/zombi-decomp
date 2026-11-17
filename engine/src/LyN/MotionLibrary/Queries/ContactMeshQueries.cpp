#include "MotionLibrary/Queries/ContactMeshQueries.h"

#include <bit>

#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Queries/ContactQueries.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

// ContactMeshQueries (source): the contact queries against a triangle mesh and the face routines they use.
//   - triangleFace: a triangle as a polytope face (its plane and its three side planes), 0x8C74D0 / 0x8C7890.
//   - contactsSphereTriangle, contactsCapsuleTriangle, contactsBoxTriangle: one cast against one triangle (the
//     capsule and the box fall back to the GJK distance when the face gives no contact).
//   - contactsSphereMesh, contactsCapsuleMesh, contactsBoxMesh: the same against every triangle the tree gives.
//   - boxFace, boxFacePlane, sphereAgainstFace, segmentAgainstFace: the face routines (0x8D0970, 0x894450, 0x894950).
// Was: contact_mesh.cpp (the triangle and mesh queries), contact_polytope.cpp (the face routines).
// Specified in docs/formats/motion_library.md 7.1.

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kTriangleSides = 3;  // a triangle's vertices and side planes

// The GJK walk's iteration limit for the triangle against the capsule's axis or the box (0x8BD7D0, 0x8BD6D0)
constexpr i32 kGjkMaxIterations = 16;

constexpr f32 kFloatMax = std::bit_cast<f32>(0x7F7FFFFFu);  // 0xCB2290 / 0xDB5A00
constexpr f32 kParallel = std::bit_cast<f32>(0x3727C5ACu);  // 0xCB28A0: 1e−5
constexpr u32 kFaceKey = 0xFFFF0000u;                       // the key the face routines give (+0x2C)

// A box's six face directions in the order the box routine walks them (0xDB59A0 ...): +x, −x, +y, −y, +z, −z
constexpr u32 kBoxDirectionCount = 6;
const V4 kDirections[kBoxDirectionCount] = {{1, 0, 0, 0},  {-1, 0, 0, 0}, {0, 1, 0, 0},
                                            {0, -1, 0, 0}, {0, 0, 1, 0},  {0, 0, -1, 0}};

// XORPS with the sign mask (unused in this file)
[[maybe_unused]] V4 flipSign(V4 v) { return -v; }

// z + (x + y): how the triangle routines sum a product's lanes
f32 sumXYZ(V4 product) { return product.z + (product.x + product.y); }

// The triangle as a polytope face (0x8C74D0, 0x8C7890, the same head): its unit normal
// ((v1 − v0) × (v2 − v1), scaled by 1 / sqrt of its length², z + (x + y)), turned away from `ref` (the
// cast shape: negated when 0 < n·(v0 − ref)), and the planes of its three sides, each the edge × the
// normal normalised, with its offset taken at the edge's first vertex
struct TriangleFace {
    V4 face;
    V4 sides[kTriangleSides];
};

TriangleFace triangleFace(const V4 triangle[3], V4 ref) {
    const V4 one = V4::splat(1.0f);
    const V4 relative0 = triangle[0] - ref;
    const V4 edges[kTriangleSides] = {triangle[1] - triangle[0], triangle[2] - triangle[1], triangle[0] - triangle[2]};
    const V4 rawNormal = cross4(edges[0], edges[1]);
    const V4 rawSquared = rawNormal * rawNormal;
    const V4 normal = (one / sqrt4(rawSquared.zzzz() + (rawSquared.xxxx() + rawSquared.yyyy()))) * rawNormal;
    TriangleFace result;

    for (u32 i = 0; i < kTriangleSides; i++) {
        const V4 sideRaw = cross4(edges[i], normal);
        const V4 sideSquared = sideRaw * sideRaw;
        const V4 side = sideRaw * (one / sqrt4(sideSquared.zzzz() + (sideSquared.xxxx() + sideSquared.yyyy())));

        result.sides[i] = {side.x, side.y, side.z, sumXYZ(side * triangle[i])};
    }

    const V4 towardsRef = normal * relative0;
    const V4 faceNormal = 0.0f < sumXYZ(towardsRef) ? -normal : normal;
    result.face = {faceNormal.x, faceNormal.y, faceNormal.z, sumXYZ(triangle[0] * faceNormal)};

    return result;
}

}  // namespace

void contactsSphereTriangle(const V4 triangle[3], V4 centre, f32 radius, const CastMotion& motion,
                            std::vector<Contact>& out) {
    // 0x8C74D0
    const TriangleFace face = triangleFace(triangle, centre);
    sphereAgainstFace(motion, centre, face.sides, kTriangleSides, face.face, radius, out);
}

void contactsCapsuleTriangle(const V4 triangle[3], V4 start, V4 end, f32 radius, const CastMotion& motion,
                             std::vector<Contact>& out) {
    // 0x8C7890: the face turned away from the axis' middle; failing to give a contact, 0x8BD7D0: the
    // GJK distance of the triangle and the axis (0x8B61C0) as the round shapes' contact, the
    // triangle having no radius
    const V4 middle = (start + end) / V4::splat(2.0f);
    const TriangleFace face = triangleFace(triangle, middle);

    if (segmentAgainstFace(motion, start, end, face.sides, kTriangleSides, face.face, radius, out)) return;

    const Gjk::TriangleSide triangleSide{{triangle[0], triangle[1], triangle[2]}};
    const Gjk::SegmentSide segmentSide{start, end};
    Contact contact;

    if (roundContact(Gjk::distance(triangleSide, segmentSide, kGjkMaxIterations), 0.0f, radius, contact)) {
        out.push_back(contact);
    }
}

void contactsBoxTriangle(const V4 triangle[3], const BoxCast& box, const CastMotion& motion,
                         std::vector<Contact>& out) {
    // 0x8C70D0: the face turned away from the box's centre; with no contact added, 0x8BD6D0: the GJK
    // distance of the triangle (A, no radius) and the box (B) as the round shapes' contact
    const TriangleFace face = triangleFace(triangle, box.centre);
    const size_t before = out.size();

    if (boxAgainstFace(motion, box, face.face.masked(), face.sides, kTriangleSides, face.face, 0.0f, out) != before) {
        return;
    }

    const Gjk::TriangleSide triangleSide{{triangle[0], triangle[1], triangle[2]}};
    const Gjk::BoxSide boxSide{Frame{box.x, box.y, box.z, box.centre}, box.halfExtents};
    Contact contact;

    if (roundContact(Gjk::distance(triangleSide, boxSide, kGjkMaxIterations), 0.0f, 0.0f, contact)) {
        out.push_back(contact);
    }
}

namespace {

template <class Cast>
void eachTriangle(const ShapeMesh& mesh, const CastMotion& motion, std::vector<Contact>& out, Cast&& cast) {
    // 0x8C1E70 / 0x8C22E0: the tree's triangles in order, the points scaled (w cleared)
    const MeshData& data = *mesh.data;
    const V4 scale{mesh.scale.x, mesh.scale.y, mesh.scale.z, 0.0f};
    bool done = false;

    sweptCandidates(mesh, motion.boxCentre, motion.dir.xyz(), motion.length, motion.halfExtent, [&](u32 triangleIndex) {
        if (done) return;

        // A mesh with a material per triangle: the triangle's own material meets the cast shape's
        // (0x8C1C50: its group and rules against the record's +0x30 / +0x38), else it is skipped
        if (motion.castMaterial && !mesh.triangleMaterial.empty()) {
            const Material* material = mesh.materialOf(triangleIndex);
            if (!materialsMeet(*motion.castMaterial, material ? *material : Material::defaultMaterial())) return;
        }

        const auto& indices = data.triangles()[triangleIndex];
        V4 triangle[kTriangleSides];

        for (u32 i = 0; i < kTriangleSides; i++) triangle[i] = V4::from(data.points()[indices[i]]) * scale;

        const size_t before = out.size();
        cast(triangle);

        // The contacts' key: the triangle in the high half, its patch in the low half
        for (size_t i = before; i < out.size(); i++) {
            out[i].featureId = 0;
            out[i].key = u32(triangleIndex) << 16 | data.patch(triangleIndex);
        }

        if (out.size() == motion.maxHits) done = true;
    });
}

}  // namespace

void contactsSphereMesh(const ShapeMesh& mesh, V4 centre, f32 radius, const CastMotion& motion,
                        std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out,
                 [&](const V4* triangle) { contactsSphereTriangle(triangle, centre, radius, motion, out); });
}

void contactsCapsuleMesh(const ShapeMesh& mesh, V4 start, V4 end, f32 radius, const CastMotion& motion,
                         std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out,
                 [&](const V4* triangle) { contactsCapsuleTriangle(triangle, start, end, radius, motion, out); });
}

void contactsBoxMesh(const ShapeMesh& mesh, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out, [&](const V4* triangle) { contactsBoxTriangle(triangle, box, motion, out); });
}

BoxFace boxFace(V4 point, V4 halfExtents) {
    // 0x8D0970: q = |p| − he where above 0, else the largest float; the axis of the least q (a lane
    // wins over the next only when strictly less; the first of equals)
    const V4 excess = abs4(point) - halfExtents;
    const V4 q = {0.0f < excess.x ? excess.x : kFloatMax, 0.0f < excess.y ? excess.y : kFloatMax,
                  0.0f < excess.z ? excess.z : kFloatMax, 0.0f < excess.w ? excess.w : kFloatMax};
    const bool yBelowX = q.y < q.x;
    const bool zBelowX = q.z < q.x;
    const bool zBelowY = q.z < q.y;
    u32 axis;

    if (yBelowX) {
        axis = zBelowY ? 2 : 1;
    } else {
        axis = zBelowX ? 2 : 0;
    }

    BoxFace face;
    const V4 unit = kDirections[axis * 2];

    // the sign: each lane, by 0 < p·axis, the axis or its negation
    const V4 alongAxis = point * unit;
    face.normal = {0.0f < alongAxis.x ? unit.x : -unit.x, 0.0f < alongAxis.y ? unit.y : -unit.y,
                   0.0f < alongAxis.z ? unit.z : -unit.z, 0.0f < alongAxis.w ? unit.w : -unit.w};

    for (u32 i = 0; i < kBoxDirectionCount; i++) {
        // (i & 6) is the index of the +direction of direction i's axis: skip the face's own axis
        if ((i & 6) == axis * 2) continue;

        const V4 direction = kDirections[i];
        const V4 weighted = (halfExtents * direction) * direction;
        face.sides[face.count++] = {direction.x, direction.y, direction.z, weighted.hsumYXZ()};
    }

    return face;
}

V4 boxFacePlane(V4 normal, V4 halfExtents) {
    const V4 weighted = (normal * halfExtents) * normal;

    return {normal.x, normal.y, normal.z, weighted.z + (weighted.x + weighted.y)};
}

void sphereAgainstFace(const CastMotion& motion, V4 centre, const V4* sides, u32 count, V4 face, f32 radius,
                       std::vector<Contact>& out) {
    // 0x894450
    const V4 direction = motion.dir.masked();
    const V4 faceNormal = face.masked();
    const V4 denominator = dot4(direction, faceNormal);

    if (abs4(denominator).x <= kParallel) return;

    const V4 t = (V4::splat(face.w) - dot4(centre, faceNormal)) / denominator;

    if (t.x < radius) return;
    if (motion.length < t.x) return;

    const V4 hit = direction * t + centre;

    for (u32 i = 0; i < count; i++) {
        const V4 aboveSide = dot4(sides[i].masked(), hit) - V4::splat(sides[i].w);
        if (0.0f < aboveSide.x) return;
    }

    Contact contact;
    contact.normal = direction.xyz();
    contact.separation = t.x - radius;
    const V4 radiusVector = V4::splat(radius);
    contact.pointA = (radiusVector * direction + centre).xyz();
    contact.pointB = hit.xyz();
    out.push_back(contact);
}

// 0x894950 with 0x8E0DA0. One routine of the exe: it stays whole because a cut changes how the compiler inlines the
// header's vector helpers, and this module's float order must match the exe's.
bool segmentAgainstFace(const CastMotion& motion, V4 start, V4 end, const V4* sides, u32 count, V4 face, f32 radius,
                        std::vector<Contact>& out) {
    // 0x894950: the segment through the side planes in turn (two buffers, each plane's survivors the
    // next one's input)
    V4 bufferA[2] = {start, end}, bufferB[2];
    V4 *current = bufferA, *next = bufferB;
    u32 pointCount = 2;

    for (u32 i = 0; i < count; i++) {
        const V4 plane = sides[i];
        const V4 planeNormal = plane.masked();
        const V4 planeOffset = V4::splat(plane.w);

        if (pointCount == 1) {
            const V4 aboveSide = dot4(planeNormal, current[0].masked()) - planeOffset;

            if (0.0f < aboveSide.x) {
                pointCount = 0;
            } else {
                next[0] = current[0];
                pointCount = 1;
            }
        } else if (pointCount == 2) {
            const V4 masked0 = current[0].masked();
            const V4 masked1 = current[1].masked();
            const f32 distance0 = (dot4(planeNormal, masked0) - planeOffset).x;
            const f32 distance1 = (dot4(planeNormal, masked1) - planeOffset).x;
            u32 kept = 0;

            if (distance0 <= 0.0f) next[kept++] = current[0];
            if (distance1 <= 0.0f) next[kept++] = current[1];

            if (distance1 * distance0 < 0.0f) {
                // the crossing: p0 + (p1 − p0)·a / (a − b), its feature the outside point's
                const V4 t = V4::splat(distance0) / V4::splat(distance0 - distance1);
                V4 crossing = t * (masked1 - masked0) + masked0;
                crossing.w = 0.0f < distance0 ? current[0].w : current[1].w;
                next[kept++] = crossing;
            }

            pointCount = kept;
        }

        std::swap(current, next);
    }

    if (pointCount != 2) return false;

    // 0x8E0DA0: a contact for each end above the face plane by more than the radius
    const V4 faceNormal = face.masked();
    const V4 contactNormal = -faceNormal;
    const V4 faceOffset = V4::splat(face.w);
    const V4 radiusVector = V4::splat(radius);
    bool added = false;

    for (u32 k = 0; k < 2; k++) {
        const V4 endPoint = current[k].masked();
        const V4 height = dot4(endPoint, faceNormal) - faceOffset;

        if (!(radius < height.x)) continue;

        Contact contact;
        contact.normal = contactNormal.xyz();
        contact.separation = (height - radiusVector).x;
        contact.pointA = (radiusVector * contactNormal + endPoint).xyz();
        contact.pointB = (contactNormal * height + endPoint).xyz();
        contact.featureId = std::bit_cast<u32>(current[k].w);
        contact.key = kFaceKey;
        out.push_back(contact);
        added = true;

        if (out.size() == motion.maxHits) break;
    }

    return added;
}

}  // namespace LyN::MotionLibrary
