#include "MotionLibrary/Queries/contact_mesh.h"

#include "MotionLibrary/Collision/gjk_sides.h"
#include "MotionLibrary/Queries/contact_box.h"
#include "MotionLibrary/Queries/contact_polytope.h"
#include "MotionLibrary/Queries/contact_round.h"
#include "MotionLibrary/Queries/mesh_candidates.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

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

}  // namespace LyN::MotionLibrary
