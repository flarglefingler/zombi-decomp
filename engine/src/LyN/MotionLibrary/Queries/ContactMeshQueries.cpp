#include "MotionLibrary/Queries/ContactMeshQueries.h"

#include <bit>

#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Queries/ContactQueries.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

// ContactMeshQueries (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   contact_mesh.cpp                  (no class of its own)
//   contact_polytope.cpp              (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// z + (x + y): how the triangle routines sum a product's lanes
f32 sumXYZ(V4 p) { return p.z + (p.x + p.y); }

// The triangle as a polytope face (0x8C74D0, 0x8C7890, the same head): its unit normal
// ((v1 − v0) × (v2 − v1), scaled by 1 / sqrt of its length², z + (x + y)), turned away from `ref` (the
// cast shape: negated when 0 < n·(v0 − ref)), and the planes of its three sides, each the edge × the
// normal normalised, with its offset taken at the edge's first vertex
struct TriangleFace {
    V4 face;
    V4 sides[3];
};

TriangleFace triangleFace(const V4 tri[3], V4 ref) {
    const V4 one = V4::splat(1.0f);
    const V4 rel0 = tri[0] - ref;
    const V4 e[3] = {tri[1] - tri[0], tri[2] - tri[1], tri[0] - tri[2]};
    const V4 raw = cross4(e[0], e[1]);
    const V4 raw2 = raw * raw;
    const V4 normal = (one / sqrt4(raw2.zzzz() + (raw2.xxxx() + raw2.yyyy()))) * raw;
    TriangleFace f;

    for (u32 i = 0; i < 3; i++) {
        const V4 s = cross4(e[i], normal);
        const V4 s2 = s * s;
        const V4 n = s * (one / sqrt4(s2.zzzz() + (s2.xxxx() + s2.yyyy())));

        f.sides[i] = {n.x, n.y, n.z, sumXYZ(n * tri[i])};
    }

    const V4 t = normal * rel0;
    const V4 faceN = 0.0f < sumXYZ(t) ? -normal : normal;
    f.face = {faceN.x, faceN.y, faceN.z, sumXYZ(tri[0] * faceN)};
    return f;
}

}  // namespace

void contactsSphereTriangle(const V4 tri[3], V4 centre, f32 radius, const CastMotion& motion,
                            std::vector<Contact>& out) {
    // 0x8C74D0
    const TriangleFace f = triangleFace(tri, centre);
    sphereAgainstFace(motion, centre, f.sides, 3, f.face, radius, out);
}

void contactsCapsuleTriangle(const V4 tri[3], V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                             std::vector<Contact>& out) {
    // 0x8C7890: the face turned away from the axis' middle; failing to give a contact, 0x8BD7D0: the
    // GJK distance of the triangle and the axis (0x8B61C0) as the round shapes' contact, the
    // triangle having no radius
    const V4 mid = (p0 + p1) / V4::splat(2.0f);
    const TriangleFace f = triangleFace(tri, mid);
    if (segmentAgainstFace(motion, p0, p1, f.sides, 3, f.face, radius, out)) return;
    const Gjk::TriangleSide a{{tri[0], tri[1], tri[2]}};
    const Gjk::SegmentSide b{p0, p1};
    Contact c;

    if (roundContact(Gjk::distance(a, b, 16), 0.0f, radius, c)) out.push_back(c);
}

void contactsBoxTriangle(const V4 tri[3], const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    // 0x8C70D0: the face turned away from the box's centre; with no contact added, 0x8BD6D0: the GJK
    // distance of the triangle (A, no radius) and the box (B) as the round shapes' contact
    const TriangleFace f = triangleFace(tri, box.centre);
    const size_t before = out.size();
    if (boxAgainstFace(motion, box, f.face.masked(), f.sides, 3, f.face, 0.0f, out) != before) return;
    const Gjk::TriangleSide a{{tri[0], tri[1], tri[2]}};
    const Gjk::BoxSide b{Frame{box.x, box.y, box.z, box.centre}, box.halfExtents};
    Contact c;

    if (roundContact(Gjk::distance(a, b, 16), 0.0f, 0.0f, c)) out.push_back(c);
}

namespace {

template <class Cast>
void eachTriangle(const ShapeMesh& mesh, const CastMotion& motion, std::vector<Contact>& out, Cast&& cast) {
    // 0x8C1E70 / 0x8C22E0: the tree's triangles in order, the points scaled (w cleared)
    const MeshData& data = *mesh.data;
    const V4 scale{mesh.scale.x, mesh.scale.y, mesh.scale.z, 0.0f};
    bool done = false;

    sweptCandidates(mesh, motion.boxCentre, motion.dir.xyz(), motion.length, motion.halfExtent, [&](u32 k) {
        if (done) return;

        // A mesh with a material per triangle: the triangle's own material meets the cast shape's
        // (0x8C1C50: its group and rules against the record's +0x30 / +0x38), else it is skipped
        if (motion.castMaterial && !mesh.triangleMaterial.empty()) {
            const Material* m = mesh.materialOf(k);
            if (!materialsMeet(*motion.castMaterial, m ? *m : Material::defaultMaterial())) return;
        }

        const auto& t = data.triangles()[k];
        V4 tri[3];
        for (u32 i = 0; i < 3; i++) tri[i] = V4::from(data.points()[t[i]]) * scale;
        const size_t before = out.size();
        cast(tri);
        for (size_t i = before; i < out.size(); i++) {
            out[i].featureId = 0;
            out[i].key = u32(k) << 16 | data.patch(k);
        }

        if (out.size() == motion.maxHits) done = true;
    });
}

}  // namespace

void contactsSphereMesh(const ShapeMesh& mesh, V4 centre, f32 radius, const CastMotion& motion,
                        std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out, [&](const V4* tri) { contactsSphereTriangle(tri, centre, radius, motion, out); });
}

void contactsCapsuleMesh(const ShapeMesh& mesh, V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                         std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out, [&](const V4* tri) { contactsCapsuleTriangle(tri, p0, p1, radius, motion, out); });
}

void contactsBoxMesh(const ShapeMesh& mesh, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out) {
    eachTriangle(mesh, motion, out, [&](const V4* tri) { contactsBoxTriangle(tri, box, motion, out); });
}

namespace {

constexpr f32 kFloatMax = std::bit_cast<f32>(0x7F7FFFFFu);   // 0xCB2290 / 0xDB5A00
constexpr f32 kParallel = std::bit_cast<f32>(0x3727C5ACu);   // 0xCB28A0: 1e−5
constexpr u32 kFaceKey = 0xFFFF0000u;                        // the key the face routines give (+0x2C)

// The six directions the box routine walks (0xDB59A0 ...): +x, −x, +y, −y, +z, −z
const V4 kDirections[6] = {{1, 0, 0, 0}, {-1, 0, 0, 0}, {0, 1, 0, 0}, {0, -1, 0, 0}, {0, 0, 1, 0}, {0, 0, -1, 0}};

V4 flipSign(V4 v) { return -v; }  // XORPS with the sign mask

}  // namespace

BoxFace boxFace(V4 p, V4 he) {
    // 0x8D0970: q = |p| − he where above 0, else the largest float; the axis of the least q (a lane
    // wins over the next only when strictly less; the first of equals)
    const V4 a = abs4(p) - he;
    const V4 q = {0.0f < a.x ? a.x : kFloatMax, 0.0f < a.y ? a.y : kFloatMax, 0.0f < a.z ? a.z : kFloatMax,
                  0.0f < a.w ? a.w : kFloatMax};
    const bool yBelowX = q.y < q.x, zBelowX = q.z < q.x, zBelowY = q.z < q.y;
    u32 axis;

    if (yBelowX)
        axis = zBelowY ? 2 : 1;
    else
        axis = zBelowX ? 2 : 0;
    BoxFace f;
    const V4 unit = kDirections[axis * 2];

    // the sign: each lane, by 0 < p·axis, the axis or its negation
    const V4 pa = p * unit;
    f.normal = {0.0f < pa.x ? unit.x : -unit.x, 0.0f < pa.y ? unit.y : -unit.y, 0.0f < pa.z ? unit.z : -unit.z,
                0.0f < pa.w ? unit.w : -unit.w};
    for (u32 i = 0; i < 6; i++) {
        if ((i & 6) == axis * 2) continue;
        const V4 dir = kDirections[i];
        const V4 w = (he * dir) * dir;
        f.sides[f.count++] = {dir.x, dir.y, dir.z, w.hsumYXZ()};
    }

    return f;
}

V4 boxFacePlane(V4 n, V4 he) {
    const V4 t = (n * he) * n;
    return {n.x, n.y, n.z, t.z + (t.x + t.y)};
}

void sphereAgainstFace(const CastMotion& motion, V4 centre, const V4* sides, u32 count, V4 face, f32 radius,
                       std::vector<Contact>& out) {
    // 0x894450
    const V4 v = motion.dir.masked(), n = face.masked();
    const V4 denom = dot4(v, n);
    if (abs4(denom).x <= kParallel) return;
    const V4 t = (V4::splat(face.w) - dot4(centre, n)) / denom;
    if (t.x < radius) return;
    if (motion.length < t.x) return;
    const V4 hit = v * t + centre;
    for (u32 i = 0; i < count; i++) {
        const V4 s = dot4(sides[i].masked(), hit) - V4::splat(sides[i].w);
        if (0.0f < s.x) return;
    }

    Contact c;
    c.normal = v.xyz();
    c.separation = t.x - radius;
    const V4 r = V4::splat(radius);
    c.pointA = (r * v + centre).xyz();
    c.pointB = hit.xyz();
    out.push_back(c);
}

bool segmentAgainstFace(const CastMotion& motion, V4 p0, V4 p1, const V4* sides, u32 count, V4 face, f32 radius,
                        std::vector<Contact>& out) {
    // 0x894950: the segment through the side planes in turn (two buffers, each plane's survivors the
    // next one's input)
    V4 bufA[2] = {p0, p1}, bufB[2];
    V4 *cur = bufA, *next = bufB;
    u32 n = 2;

    for (u32 i = 0; i < count; i++) {
        const V4 pl = sides[i];
        const V4 nn = pl.masked();
        const V4 d = V4::splat(pl.w);

        if (n == 1) {
            const V4 s = dot4(nn, cur[0].masked()) - d;
            if (0.0f < s.x) {
                n = 0;
            } else {
                next[0] = cur[0];
                n = 1;
            }
        } else if (n == 2) {
            const V4 m0 = cur[0].masked(), m1 = cur[1].masked();
            const f32 a = (dot4(nn, m0) - d).x, b = (dot4(nn, m1) - d).x;
            u32 kept = 0;

            if (a <= 0.0f) next[kept++] = cur[0];
            if (b <= 0.0f) next[kept++] = cur[1];
            if (b * a < 0.0f) {
                // the crossing: p0 + (p1 − p0)·a / (a − b), its feature the outside point's
                const V4 t = V4::splat(a) / V4::splat(a - b);
                V4 x = t * (m1 - m0) + m0;
                x.w = 0.0f < a ? cur[0].w : cur[1].w;
                next[kept++] = x;
            }

            n = kept;
        }

        std::swap(cur, next);
    }

    if (n != 2) return false;

    // 0x8E0DA0: a contact for each end above the face plane by more than the radius
    const V4 fn = face.masked();
    const V4 nn = -fn;
    const V4 d = V4::splat(face.w);
    const V4 r = V4::splat(radius);
    bool added = false;

    for (u32 k = 0; k < 2; k++) {
        const V4 pk = cur[k].masked();
        const V4 s = dot4(pk, fn) - d;
        if (!(radius < s.x)) continue;
        Contact c;
        c.normal = nn.xyz();
        c.separation = (s - r).x;
        c.pointA = (r * nn + pk).xyz();
        c.pointB = (nn * s + pk).xyz();
        c.featureId = std::bit_cast<u32>(cur[k].w);
        c.key = kFaceKey;
        out.push_back(c);
        added = true;
        if (out.size() == motion.maxHits) break;
    }

    return added;
}

}  // namespace LyN::MotionLibrary
