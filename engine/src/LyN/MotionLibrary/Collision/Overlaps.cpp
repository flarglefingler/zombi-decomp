#include "MotionLibrary/Collision/Overlaps.h"

#include <cmath>
#include <algorithm>
#include <vector>

#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Collision/CollideTriangle.h"

// Overlaps (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   overlap_tests.cpp                 (no class of its own)
//   overlap_record.cpp                (no class of its own)
//   overlap_mesh_box.cpp              (no class of its own)
//   overlap_mesh_sphere.cpp           (no class of its own)
//   overlap_triangle_box.cpp          (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// 0x925EF0 (the sphere pair's vt+4): the centres' squared distance, (y² + x²) + z², at most the
// radii's sum squared (B's radius first)
bool sphereSphere(const CollisionPair& p) {
    const auto& a = static_cast<const ShapeSphere&>(*p.shapeA);
    const auto& b = static_cast<const ShapeSphere&>(*p.shapeB);
    const f32 r = b.radius + a.radius;
    const f32 dx = p.frameA.t.x - p.frameB.t.x, dy = p.frameA.t.y - p.frameB.t.y, dz = p.frameA.t.z - p.frameB.t.z;

    return (dy * dy + dx * dx) + dz * dz <= r * r;
}

// 0x926970 (from 0x926B10, the sphere–capsule pair's vt+4, the frames' w lanes masked): the
// sphere's centre in the capsule's frame (each row's ((r.y·d.y + r.x·d.x) + r.z·d.z)), its height
// along the axis beyond the half length (MAXPS with 0), then (h² + x²) + z² against the radii's sum
// squared
bool sphereCapsule(const ShapeSphere& s, const Frame& fs, const ShapeCapsule& c, const Frame& fc) {
    const f32 dx = fs.t.x - fc.t.x, dy = fs.t.y - fc.t.y, dz = fs.t.z - fc.t.z;
    const f32 x = (fc.r0.y * dy + fc.r0.x * dx) + fc.r0.z * dz;
    const f32 y = (fc.r1.y * dy + fc.r1.x * dx) + fc.r1.z * dz;
    const f32 z = (fc.r2.y * dy + fc.r2.x * dx) + fc.r2.z * dz;
    const f32 h0 = std::fabs(y) - c.halfLength;
    const f32 h = h0 > 0.0f ? h0 : 0.0f;  // MAXPS(h0, 0): 0 for a NaN
    const f32 r = s.radius + c.radius;

    return (h * h + x * x) + z * z <= r * r;
}

// 0x92E0A0 (from 0x92E470, the capsule pair's vt+4, the frames' w lanes masked): the closest points
// of the two core segments (each P − u to P + u, u = halfLength × the frame's Y row), clamped to
// them as Eberly's, and their squared distance, (y² + x²) + z², against the radii's sum squared
bool capsuleCapsule(const ShapeCapsule& ca, const Frame& fa, const ShapeCapsule& cb, const Frame& fb) {
    const f32 ha = ca.halfLength;
    const f32 uax = ha * fa.r1.x, uay = ha * fa.r1.y, uaz = ha * fa.r1.z;
    const f32 d1x = uax * 2.0f, d1y = uay * 2.0f, d1z = uaz * 2.0f;
    const f32 hb = cb.halfLength;
    const f32 ubx = hb * fb.r1.x, uby = hb * fb.r1.y, ubz = hb * fb.r1.z;
    const f32 d2x = ubx * 2.0f, d2y = uby * 2.0f, d2z = ubz * 2.0f;

    // r = (P1 − uA) − (P2 − uB)
    const f32 rx = (fa.t.x - uax) - (fb.t.x - ubx);
    const f32 ry = (fa.t.y - uay) - (fb.t.y - uby);
    const f32 rz = (fa.t.z - uaz) - (fb.t.z - ubz);
    const f32 a = (d1y * d1y + d1x * d1x) + d1z * d1z;
    const f32 b = (d1y * d2y + d1x * d2x) + d1z * d2z;
    const f32 e = (d2y * d2y + d2x * d2x) + d2z * d2z;
    const f32 c = (d1y * ry + d1x * rx) + d1z * rz;
    const f32 f = (ry * d2y + rx * d2x) + rz * d2z;
    f32 denom = a * e - b * b;
    f32 sN, sD, tN, tD;

    if (std::fabs(denom) <= a * 1e-05f) {
        // Parallel: s 0, t from f / e
        sN = 0.0f;
        sD = e;
        tN = f;
        tD = e;
    } else {
        sN = f * b - c * e;
        tN = a * f - c * b;
        sD = denom;
        tD = denom;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = f;
            tD = e;
        } else if (denom < sN) {
            sN = denom;
            tN = f + b;
            tD = e;
        }
    }

    f32 sc = 0.0f, tc = 0.0f;
    if (tN < 0.0f) {
        tc = 0.0f;
        const f32 n = -c;
        if (!(n < 0.0f)) sc = a < n ? 1.0f : n / a;
    } else if (tD < tN) {
        tc = 1.0f;
        const f32 n = -c + b;
        if (!(n < 0.0f)) sc = a < n ? 1.0f : n / a;
    } else {
        sc = sN / sD;
        tc = tN / tD;
    }

    const f32 px = (sc * d1x + rx) - tc * d2x;
    const f32 py = (sc * d1y + ry) - tc * d2y;
    const f32 pz = (sc * d1z + rz) - tc * d2z;
    const f32 r = ca.radius + cb.radius;

    return (py * py + px * px) + pz * pz <= r * r;
}

// 0x926450 (from 0x9265D0, the sphere–box pair's vt+4, the frames' w lanes masked): the sphere's
// centre in the box's frame (each row's (r.y·d.y + r.x·d.x) + r.z·d.z), each component's distance
// beyond the half extent (MAXPS with 0), its length squared (y² + x²) + z² against the radius squared
bool sphereBox(const ShapeSphere& s, const Frame& fs, const ShapeBox& b, const Frame& fb) {
    const Frame f = masked(fb);
    const V4 local = rowDots(f.rotation(), masked(fs).t - f.t);
    const V4 q = max4(abs4(local) - V4::from(b.halfExtents), V4{});

    return dot3(q, q) <= s.radius * s.radius;
}

// 0x92A050 (the box pair's vt+4, the frames' w lanes masked): the separating axes of two boxes
// (Gottschalk's fifteen) with 1e−5 added to the rotation's magnitudes (0xCB37B0, w 0): B in A's
// frame, R = A's rows · B's (each (y + x) + z), t = (B.t − A.t) in A's frame (rowDots); A's three
// axes, B's three, then A's axes × B's three at a time
bool boxBox(const ShapeBox& ba, const Frame& fa0, const ShapeBox& bb, const Frame& fb0) {
    const Frame a = masked(fa0), b = masked(fb0);
    const V4 ha = V4::from(ba.halfExtents), hb = V4::from(bb.halfExtents);
    auto row = [&](V4 ai) { return V4{dot3(b.r0, ai), dot3(b.r1, ai), dot3(b.r2, ai), 0}; };
    const V4 r0 = row(a.r0), r1 = row(a.r1), r2 = row(a.r2);
    const V4 t = rowDots(a.rotation(), b.t - a.t);
    const V4 eps{1e-5f, 1e-5f, 1e-5f, 0};
    const V4 q0 = abs4(r0) + eps, q1 = abs4(r1) + eps, q2 = abs4(r2) + eps;

    auto within = [](V4 v, V4 r) {
        const V4 m = abs4(v);
        return m.x <= r.x && m.y <= r.y && m.z <= r.z && m.w <= r.w;
    };

    // A's axes
    if (!within(t, rowDots({q0, q1, q2}, hb) + ha)) return false;

    // B's axes
    const V4 tb = t.zzzz() * r2 + (t.yyyy() * r1 + t.xxxx() * r0);
    if (!within(tb, (ha.zzzz() * q2 + (ha.yyyy() * q1 + ha.xxxx() * q0)) + hb)) return false;

    // A's axes × B's (|R|'s rows against B's half extents turned: 0x9122C0's sum for the last)
    auto across = [&](V4 q) { return q.yzx() * hb.zxy() + q.zxy() * hb.yzx(); };
    if (!within(t.zzzz() * r1 - t.yyyy() * r2, (ha.yyyy() * q2 + ha.zzzz() * q1) + across(q0))) return false;
    if (!within(t.xxxx() * r2 - t.zzzz() * r0, (ha.xxxx() * q2 + ha.zzzz() * q0) + across(q1))) return false;

    return within(t.yyyy() * r0 - t.xxxx() * r1, (ha.xxxx() * q1 + ha.yyyy() * q0) + across(q2));
}

}  // namespace

bool overlapShapes(const CollisionPair& p) {
    // 0x88C150's table entry, then its vt+4
    const u32 ta = p.shapeA->type() & 0x7FFF, tb = p.shapeB->type() & 0x7FFF;
    if (ta == 2 && tb == 2) return sphereSphere(p);
    if (ta == 2 && tb == 4)
        return sphereCapsule(static_cast<const ShapeSphere&>(*p.shapeA), p.frameA,
                             static_cast<const ShapeCapsule&>(*p.shapeB), p.frameB);
    if (ta == 4 && tb == 2)  // 0x907C00: the pair swapped into 0x926B10
        return sphereCapsule(static_cast<const ShapeSphere&>(*p.shapeB), p.frameB,
                             static_cast<const ShapeCapsule&>(*p.shapeA), p.frameA);
    if (ta == 4 && tb == 4)
        return capsuleCapsule(static_cast<const ShapeCapsule&>(*p.shapeA), p.frameA,
                              static_cast<const ShapeCapsule&>(*p.shapeB), p.frameB);
    if (ta == 2 && tb == 3)  // 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*p.shapeA), p.frameA, static_cast<const ShapeBox&>(*p.shapeB),
                         p.frameB);
    if (ta == 3 && tb == 2)  // 0x907AA0: the pair swapped into 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*p.shapeB), p.frameB, static_cast<const ShapeBox&>(*p.shapeA),
                         p.frameA);
    if (ta == 3 && tb == 3)  // 0x92A050
        return boxBox(static_cast<const ShapeBox&>(*p.shapeA), p.frameA, static_cast<const ShapeBox&>(*p.shapeB),
                      p.frameB);

    // MPR (0x91ACF0): the box–capsule pair and every pair with a hull, written for the lower type
    // first; the other order swaps the pair into it (0x906B80 for capsule–box, the hull rows'
    // likewise)
    const bool hull = (ta == 5 || tb == 5) && ta >= 2 && ta <= 5 && tb >= 2 && tb <= 5;
    if ((ta == 3 && tb == 4) || (hull && ta <= tb)) return mprOverlap(p);
    if ((ta == 4 && tb == 3) || (hull && tb < ta)) return mprOverlap(p.swapped());

    // The meshes' pairs (the zones' overlaps, vt+4): a sphere or a box with a mesh, whose triangles
    // are filtered by the materials' groups and rules (0x91C940, 0x91E730; the other order's
    // wrappers 0x907940 and 0x907520 swap the pair into them)
    constexpr u32 mesh = Shape::kTriMesh, box = Shape::kBox & 0x7FFF, sphere = Shape::kSphere & 0x7FFF;
    if (ta == mesh && tb == box) return overlapMeshBox(p, MeshOverlapFilter::pair());
    if (ta == box && tb == mesh) return overlapMeshBox(p.swapped(), MeshOverlapFilter::pair());
    if (ta == mesh && tb == sphere) return overlapMeshSphere(p, MeshOverlapFilter::pair());
    if (ta == sphere && tb == mesh) return overlapMeshSphere(p.swapped(), MeshOverlapFilter::pair());

    // [I] the capsule's and the hull's mesh pairs (0x920EA0, 0x925560's neighbours) and type 7's aren't transcribed (Overlaps.h)
    return false;
}

bool overlapShapesQuery(const CollisionPair& p, u32 materialAny, u32 materialAll) {
    // 0x88C150's table entry, then its vt+8
    const u32 ta = p.shapeA->type() & 0x7FFF, tb = p.shapeB->type() & 0x7FFF;
    constexpr u32 mesh = Shape::kTriMesh, box = Shape::kBox & 0x7FFF, sphere = Shape::kSphere & 0x7FFF;
    const MeshOverlapFilter filter = MeshOverlapFilter::query(materialAny, materialAll);

    if (ta == mesh && tb == box) return overlapMeshBox(p, filter);                  // 0x91EE90
    if (ta == box && tb == mesh) return overlapMeshBox(p.swapped(), filter);        // 0x908860
    if (ta == mesh && tb == sphere) return overlapMeshSphere(p, filter);            // 0x91CF20
    if (ta == sphere && tb == mesh) return overlapMeshSphere(p.swapped(), filter);  // 0x908DC9's

    return overlapShapes(p);
}

namespace {

void link(std::vector<OverlapRecord*>& ring, OverlapRecord* r) {
    if (ring.empty())
        ring.push_back(r);
    else
        ring.insert(ring.begin() + 1, r);
}

void unlink(std::vector<OverlapRecord*>& ring, OverlapRecord* r) {
    auto it = std::find(ring.begin(), ring.end(), r);
    if (it == ring.end()) return;
    if (it == ring.begin() && ring.size() > 1) {
        // The head was r: the new head is r's previous, the ring's last
        ring.front() = ring.back();
        ring.pop_back();
        return;
    }

    ring.erase(it);
}

}  // namespace

i32 OverlapRecord::find(u16 a, u16 b) const {
    for (size_t i = 0; i < pairs.size(); i++)
        if (u16(pairs[i]) == a && u16(pairs[i] >> 16) == b) return i32(i);
    return -1;
}

void OverlapRecord::removeAt(u32 i) {
    pairs[i] = pairs.back();
    pairs.pop_back();
}

void linkOverlap(OverlapRecord& r) {
    link(r.bodyA->overlaps, &r);
    link(r.bodyB->overlaps, &r);
}

void unlinkOverlap(OverlapRecord& r) {
    unlink(r.bodyA->overlaps, &r);
    unlink(r.bodyB->overlaps, &r);
}

bool overlapMeshBox(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91EEB6 to 0x91EF3E)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91EF53 to 0x91F055: the box in the mesh's frame, its box (the shape's vt+8) divided by the
    // mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const Aabb bounds = box.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The box's half extents (+0x18) with the w lane cleared
    const V4 half = V4::from(box.halfExtents).masked();
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91F224)

    for (u16 t : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (Overlaps.h)
            const Material* material = mesh.materialOf(t);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91F268 to 0x91F51D: the triangle's three points (the index array +0x24 at 3t + k, no
        // 16-bit wrap), each scaled, through the mesh's frame, less the box's centre, then onto the
        // box's axes (the rows' dots summed (y + x) + z)
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(u32(t) * 3u + k)];
            const V4 scaled = V4{mesh.scale.x * p.x, mesh.scale.y * p.y, mesh.scale.z * p.z, 0};
            const V4 relative = frameA.apply(scaled) - frameB.t;

            return rowDots(frameB.rotation(), relative).xyz();
        };

        if (overlapTriangleBox(point(0), point(1), point(2), half.xyz())) return true;  // 0x8CD280
    }

    return false;
}

bool overlapMeshSphere(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91CF46 to 0x91CFC5)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91CFFC to 0x91D0F7: the sphere in the mesh's frame (0x8E1E30 for the inverse, 0x88C560 for
    // the rotation, the centre ((r0·x + t) + r1·y) + r2·z), its box (the shape's vt+8) divided by
    // the mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const V4 centre = local.t;
    const Aabb bounds = sphere.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The radius squared (MULPS 0x91CFE2)
    const f32 radiusSquared = sphere.radius * sphere.radius;
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91D2A0)

    for (u16 t : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (Overlaps.h)
            const Material* material = mesh.materialOf(t);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91D2DF to 0x91D3E5: the triangle's three points (the index array +0x24 at 3t + k), each
        // scaled, the w lane cleared; they stay in the mesh's frame
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(u32(t) * 3u + k)];
            return V4{mesh.scale.x * p.x, mesh.scale.y * p.y, mesh.scale.z * p.z, 0};
        };

        const V4 nearest = closestPointOnTriangle(centre, point(0), point(1), point(2));  // 0x8CB7D0

        // 0x91D411 to 0x91D448: the centre less the point, squared and summed (y² + x²) + z², against
        // the radius squared (CMPLEPS)
        const V4 d = centre - nearest;
        if (dot3(d, d) <= radiusSquared) return true;
    }

    return false;
}

namespace {

// MAXPS / MINPS: the second operand when the comparison fails or either is a NaN
inline f32 maxps(f32 a, f32 b) { return a > b ? a : b; }
inline f32 minps(f32 a, f32 b) { return a < b ? a : b; }

// 0x8D0B10 (and the inline copies): a × b, each component's minuend from the second vector's
// lane: (b.z·a.y − b.y·a.z, b.x·a.z − b.z·a.x, b.y·a.x − b.x·a.y)
inline Vec3 crossBA(Vec3 a, Vec3 b) { return {b.z * a.y - b.y * a.z, b.x * a.z - b.z * a.x, b.y * a.x - b.x * a.y}; }

// 0x879770 (and the inline copies): the dot product, summed (y + x) + z
inline f32 project(Vec3 p, Vec3 axis) { return (p.y * axis.y + p.x * axis.x) + p.z * axis.z; }

// The reach of the box along `axis`: (hx·|x| + hy·|y|) + hz·|z|
inline f32 reach(Vec3 half, Vec3 axis) {
    return (half.x * std::fabs(axis.x) + half.y * std::fabs(axis.y)) + half.z * std::fabs(axis.z);
}

// The axis separates when the box's reach is below the larger of the triangle's lowest projection
// and its highest negated (MAXPS(−max, min)): the triangle lies beyond the reach on one side
inline bool separates(f32 reachAlong, f32 lo, f32 hi) { return reachAlong < maxps(-hi, lo); }

// An axis from an edge with three projections (the second to ninth tests)
inline bool separatesThree(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 axis, f32 r) {
    const f32 d0 = project(p0, axis), d1 = project(p1, axis), d2 = project(p2, axis);
    const f32 lo = minps(d0, minps(d1, d2));
    const f32 hi = maxps(maxps(d0, d1), d2);

    return separates(r, lo, hi);
}

}  // namespace

bool overlapTriangleBox(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 half) {
    // The edges (p1 − p0, p2 − p1, p0 − p2) and the unit axes the library keeps (X at 0xD25130)
    const Vec3 e0 = {p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    const Vec3 e1 = {p2.x - p1.x, p2.y - p1.y, p2.z - p1.z};
    const Vec3 e2 = {p0.x - p2.x, p0.y - p2.y, p0.z - p2.z};
    const Vec3 ux = {1.0f, 0.0f, 0.0f}, uy = {0.0f, 1.0f, 0.0f}, uz = {0.0f, 0.0f, 1.0f};

    // The X axis crossed with each edge, written out (e × X): the box's reach has no X term
    auto edgeAcrossX = [&](Vec3 e) {
        return Vec3{e.z * ux.y - e.y * ux.z, e.x * ux.z - e.z * ux.x, e.y * ux.x - e.x * ux.y};
    };

    auto reachYZ = [&](Vec3 a) { return half.y * std::fabs(a.y) + half.z * std::fabs(a.z); };

    // 1: e0 × X, with the first and last point (the first edge is perpendicular to the axis)
    {
        const Vec3 a = edgeAcrossX(e0);
        const f32 d0 = project(p0, a), d2 = project(p2, a);
        if (separates(reachYZ(a), minps(d0, d2), maxps(d0, d2))) return false;
    }

    // 2, 3: e1 × X, e2 × X
    for (const Vec3& e : {e1, e2}) {
        const Vec3 a = edgeAcrossX(e);
        if (separatesThree(p0, p1, p2, a, reachYZ(a))) return false;
    }

    // 4: e0 × Y, written out
    {
        const Vec3 a = {e0.z * 1.0f - e0.y * 0.0f, e0.x * 0.0f - e0.z * 0.0f, e0.y * 0.0f - e0.x * 1.0f};
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // 5, 6: Y × e1, Y × e2 (0x8D0B10)
    for (const Vec3& e : {e1, e2}) {
        const Vec3 a = crossBA(uy, e);
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // 7, 8, 9: Z × e0, Z × e1, Z × e2
    for (const Vec3& e : {e0, e1, e2}) {
        const Vec3 a = crossBA(uz, e);
        if (separatesThree(p0, p1, p2, a, reach(half, a))) return false;
    }

    // The box's axes: the triangle's highest coordinate below −h, its lowest above h. The maximum
    // is taken over the second and third point first, then the first
    const f32 v0[3] = {p0.x, p0.y, p0.z}, v1[3] = {p1.x, p1.y, p1.z}, v2[3] = {p2.x, p2.y, p2.z};
    const f32 h[3] = {half.x, half.y, half.z};
    for (int k = 0; k < 3; k++) {
        const f32 hi = maxps(v0[k], maxps(v1[k], v2[k]));
        if (hi < -h[k]) return false;
        const f32 lo = minps(v0[k], minps(v1[k], v2[k]));
        if (h[k] < lo) return false;
    }

    // The triangle's plane: n = e0 × e1, |n·p0| within the box's reach along n
    const Vec3 n = crossBA(e0, e1);
    return std::fabs(project(p0, n)) <= reach(half, n);
}

}  // namespace LyN::MotionLibrary
