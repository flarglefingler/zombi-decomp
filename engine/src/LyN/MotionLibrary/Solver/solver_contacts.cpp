#include "MotionLibrary/Solver/solver_contacts.h"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "MotionLibrary/body.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Collision/manifold.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

namespace LyN::MotionLibrary {

namespace {


// The body at its centre of mass (0x90A210): its rotation's rows and ((Y·cy + X·cx) + Z·cz) + T
struct MassFrame {
    M34 r;
    V4 com;
};

MassFrame massFrame(const RigidBody& b) {
    const Transform& t = b.transform();
    const V4 c = V4::from(b.localCenterOfMass());
    const V4 x = V4::from(t.x), y = V4::from(t.y), z = V4::from(t.z);

    return {{x, y, z}, ((y * c.yyyy() + x * c.xxxx()) + z * c.zzzz()) + V4::from(t.t)};
}

// The arm of a point in the body: (r0·d.x + r1·d.y) + r2·d.z
V4 arm(const M34& r, V4 d) { return (r.r0 * d.xxxx() + r.r1 * d.yyyy()) + r.r2 * d.zzzz(); }

// B's point in the world: T + ((r1·p.y + r0·p.x) + r2·p.z)
V4 worldPoint(const Frame& f, V4 p) { return f.t + mulRows(f.rotation(), p); }

// [I] A null material (a .gml id not found: the exe would read through it) is the default one
const Material& materialOf(const Body& body, u16 entry, u32 key) {
    const Shape& shape = *body.entries()[entry].shape;
    const Material* m = shape.material;
    if ((shape.type() & 0x7FFF) == Shape::kTriMesh) {
        const auto& mesh = static_cast<const ShapeMesh&>(shape);
        if (!mesh.triangleMaterial.empty()) {
            const u32 tri = key >> 16;
            const u8 pick = tri < mesh.triangleMaterial.size() ? mesh.triangleMaterial[tri] : 0;
            m = pick < mesh.triangleMaterials.size() ? mesh.triangleMaterials[pick] : nullptr;
        }
    }

    return m ? *m : Material::defaultMaterial();
}

struct Common {
    const RigidBody* a;
    MassFrame fa;
    V4 com, v, w;  // A's local centre of mass, its velocities
    Frame fb;
    u16 ia, ib;
    V4 mu;
    f32 restitution;
    V4 negBetaInvH, pen, cut;
};

Common common(const Manifold& m, const ContactConstants& c) {
    const ContactRecord& rec = *m.record;
    const auto& a = static_cast<const RigidBody&>(*rec.bodyA);
    const Body& b = *rec.bodyB;
    Common k;

    k.a = &a;
    k.fa = massFrame(a);
    k.com = V4::from(a.localCenterOfMass());
    k.v = V4::from(a.linearVelocity);
    k.w = V4::from(a.angularVelocity);
    k.fb = Frame::from(b.transform());
    k.ia = a.islandSlot;
    k.ib = b.islandSlot;
    const ManifoldPoint& p0 = m.points[0];
    const Material& ma = materialOf(a, p0.shapeA, p0.key);
    const Material& mb = materialOf(b, p0.shapeB, p0.key);

    k.mu = V4::splat(std::sqrt(ma.friction * mb.friction));
    k.restitution = mb.restitution - ma.restitution >= 0.0f ? mb.restitution : ma.restitution;
    k.negBetaInvH = V4::splat(-(c.baumgarte * c.invH));
    k.pen = V4::splat(c.allowedPenetration);
    k.cut = V4::splat(c.restitutionCut);

    return k;
}

// The normal row's bias: the Baumgarte term (depth + allowed penetration)·(−β/h), or the
// restitution's vn·e (only below the cut) when that one is the larger in magnitude
template <typename K>
V4 normalBias(const K& k, V4 delta, V4 n, V4 vn) {
    const V4 depth = dot4(delta, -n);
    const V4 baum = (depth + k.pen) * k.negBetaInvH;
    const V4 rest = selectLess(vn - k.cut, V4::splat(0.0f), vn * V4::splat(k.restitution), V4::splat(0.0f));

    return selectLess(abs4(baum) - abs4(rest), V4::splat(0.0f), rest, baum);
}

// Both bodies of a two-body manifold (0x90BD90 / 0x90AA60's head): their mass frames, local
// centres of mass and velocities (w masked), the pair's friction and restitution
struct Common2 {
    MassFrame fa, fb;
    V4 comA, comB, vA, wA, vB, wB;
    u16 ia, ib;
    V4 mu;
    f32 restitution;
    V4 negBetaInvH, pen, cut;
    f32 invH;
};

Common2 common2(const Manifold& m, const ContactConstants& c) {
    const ContactRecord& rec = *m.record;
    const auto& a = static_cast<const RigidBody&>(*rec.bodyA);
    const auto& b = static_cast<const RigidBody&>(*rec.bodyB);
    Common2 k;

    k.fa = massFrame(a);
    k.fb = massFrame(b);
    k.comA = V4::from(a.localCenterOfMass());
    k.comB = V4::from(b.localCenterOfMass());
    k.vA = V4::from(a.linearVelocity);
    k.wA = V4::from(a.angularVelocity);
    k.vB = V4::from(b.linearVelocity);
    k.wB = V4::from(b.angularVelocity);
    k.ia = a.islandSlot;
    k.ib = b.islandSlot;
    const ManifoldPoint& p0 = m.points[0];
    const Material& ma = materialOf(a, p0.shapeA, p0.key);
    const Material& mb = materialOf(b, p0.shapeB, p0.key);

    k.mu = V4::splat(std::sqrt(ma.friction * mb.friction));
    k.restitution = mb.restitution - ma.restitution >= 0.0f ? mb.restitution : ma.restitution;
    k.negBetaInvH = V4::splat(-(c.baumgarte * c.invH));
    k.pen = V4::splat(c.allowedPenetration);
    k.cut = V4::splat(c.restitutionCut);
    k.invH = c.invH;

    return k;
}

// A two-body normal row (0x90BD90 / 0x90AA60): Jl = −n, JaA = (Δ/2 + rA) × −n,
// JaB = −n × (rB − Δ/2), Δ = (comB + rB) − (comA + rA), the bias as for one body with vn the
// relative velocity's
void normalRow2(NormalRow2& nr, const Common2& k, V4 rA, V4 rB, V4 n, V4 vn) {
    const V4 delta = (k.fb.com + rB) - (k.fa.com + rA);
    const V4 half = V4::splat(0.5f) * delta;
    const V4 negN = -n;

    nr.bias = normalBias(k, delta, n, vn);
    nr.jl = negN;
    nr.jaA = cross4(half + rA, negN);
    nr.jaB = cross4(negN, rB - half);
}

}  // namespace

void setupContactPoints(Manifold& m, const ContactConstants& c, SolverState& s, SolverRows& rows) {
    const Common k = common(m, c);
    for (u32 i = 0; i < m.count; i++) {
        ManifoldPoint& p = m.points[i];
        NormalRow& nr = rows.normals.emplace_back();
        FrictionRow& f1 = rows.frictions.emplace_back();
        FrictionRow& f2 = rows.frictions.emplace_back();
        const V4 d = V4::from(p.localA) - k.com;
        const V4 rA = arm(k.fa.r, d);
        const V4 n = V4::from(p.normal);
        const V4 u = -(k.v + cross4(k.w, rA));
        const V4 vn = dot4(n, u);

        // The tangent: the sliding direction, or any perpendicular when it's under 1e−3
        const V4 t = u - vn * n;
        const V4 tt = dot4(t, t);
        const V4 t0 = selectLess(tt - V4::splat(9.9999997e-07f), V4::splat(0.0f), perpendicular(n), t);

        nr.slot = s.nextSlot++;
        p.rowSlot = nr.slot;
        f1.slot = s.nextSlot++;
        f2.slot = s.nextSlot++;
        s.lambda.resize(s.nextSlot);
        const V4 t1 = (V4::splat(1.0f) / sqrt4(dot4(t0, t0))) * t0;
        const V4 t2 = cross4(n, t1);
        f1.body = f2.body = nr.body = k.ia;
        f1.other = f2.other = nr.other = k.ib;
        f1.jl = t1;
        f1.ja = cross4(rA, t1);
        f1.mu = k.mu;
        f1.normalSlot = nr.slot;
        f2.jl = t2;
        f2.ja = cross4(rA, t2);
        f2.mu = k.mu;
        f2.normalSlot = nr.slot;
        s.lambda[nr.slot] = V4::splat(p.impulse);
        const V4 delta = worldPoint(k.fb, V4::from(p.localB)) - (k.fa.com + rA);
        nr.bias = normalBias(k, delta, n, vn);
        nr.jl = -n;
        nr.ja = cross4(V4::splat(0.5f) * delta + rA, -n);
        nr.patch = nullptr;
    }
}

void setupContactPatch(Manifold& m, const ContactConstants& c, SolverState& s, SolverRows& rows) {
    const Common k = common(m, c);
    PatchRow& patch = rows.patches.emplace_back();
    patch.body = k.ia;
    patch.other = k.ib;
    patch.slot = s.nextSlot++;
    s.lambda.resize(s.nextSlot);
    V4 sum{0, 0, 0, 0};
    std::vector<V4> arms(m.count);
    for (u32 i = 0; i < m.count; i++) {
        ManifoldPoint& p = m.points[i];
        NormalRow& nr = rows.normals.emplace_back();
        nr.body = k.ia;
        nr.other = k.ib;
        nr.slot = s.nextSlot++;
        s.lambda.resize(s.nextSlot);
        p.rowSlot = nr.slot;
        const V4 d = V4::from(p.localA) - k.com;
        arms[i] = d;
        const V4 rA = arm(k.fa.r, d);
        const V4 u = -(k.v + cross4(k.w, rA));
        const V4 l0 = V4::splat(p.impulse);

        s.lambda[nr.slot] = l0;
        sum = sum + l0;
        const V4 n = V4::from(p.normal);
        nr.patch = &patch;
        const V4 delta = worldPoint(k.fb, V4::from(p.localB)) - (k.fa.com + rA);
        nr.bias = normalBias(k, delta, n, dot4(n, u));
        nr.jl = -n;
        nr.ja = cross4(delta * V4::splat(0.5f) + rA, -n);
    }

    // The patch: the points' centroid, their mean distance from it (at least 0.001 in sum), the
    // tangents from the first normal and the sliding at the centroid
    const V4 n0 = V4::from(m.points[0].normal);
    V4 centroidSum{0, 0, 0, 0}, num{0, 0, 0, 0};
    std::vector<V4> world(m.count);

    for (u32 i = 0; i < m.count; i++) {
        world[i] = k.fa.com + arm(k.fa.r, arms[i]);
        num = num + V4::splat(1.0f);
        centroidSum = centroidSum + world[i];
    }

    const V4 inv = (V4::splat(1.0f) / num).masked();
    const V4 centre = inv * centroidSum;
    V4 spread{0, 0, 0, 0};

    for (u32 i = 0; i < m.count; i++) {
        const V4 g = world[i] - centre;
        spread = spread + sqrt4(dot4(g, g));
    }

    const V4 rc = centre - k.fa.com;
    const V4 radius = max4(spread, V4::splat(0.001f)) * inv;
    const V4 negN = -n0;
    V4 t1 = cross4(negN, k.v + cross4(k.w, rc));

    auto small = [](V4 t) {
        const V4 a = abs4(t);
        return a.x < 0.001f && a.y < 0.001f && a.z < 0.001f;
    };

    if (small(t1)) {
        t1 = cross4(negN, V4{1, 0, 0, 0});
        if (small(t1)) t1 = cross4(negN, V4{0, 1, 0, 0});
    }

    t1 = t1 * (V4::splat(1.0f) / sqrt4(dot4(t1, t1)));
    const V4 t2 = cross4(negN, t1);
    patch.s = transpose({t1, t2, V4{0, 0, 0, 0}});
    patch.t = transpose({cross4(rc, t1), cross4(rc, t2), negN * radius});
    patch.mu = k.mu;
    patch.sum = sum;
}

void setupContactPoints2(Manifold& m, const ContactConstants& c, SolverState& s, SolverRows& rows) {
    const Common2 k = common2(m, c);

    // The frictions' bias (unread): the separation along the tangent times invH·−0
    const V4 fk = V4::splat(k.invH * -0.0f);
    auto frictionBias = [&](V4 delta, V4 t) {
        const V4 b = dot4(delta, t) * fk;
        return V4{b.x, b.y, b.z, std::numeric_limits<f32>::max()};
    };

    for (u32 i = 0; i < m.count; i++) {
        ManifoldPoint& p = m.points[i];
        NormalRow2& nr = rows.normals2.emplace_back();
        FrictionRow2& f1 = rows.frictions2.emplace_back();
        FrictionRow2& f2 = rows.frictions2.emplace_back();
        const V4 rA = arm(k.fa.r, V4::from(p.localA) - k.comA);
        const V4 rB = arm(k.fb.r, V4::from(p.localB) - k.comB);
        const V4 n = V4::from(p.normal);

        // The relative velocity at the point, B's less A's
        const V4 u = (cross4(k.wB, rB) + k.vB) - (k.vA + cross4(k.wA, rA));
        const V4 un = n * u;
        const V4 t = u - un.sumYXZ() * n;
        const V4 tt = dot4(t, t);
        const V4 t0 = selectLess(tt - V4::splat(9.9999997e-07f), V4::splat(0.0f), perpendicular(n), t);

        nr.slot = s.nextSlot++;
        p.rowSlot = nr.slot;
        f1.slot = s.nextSlot++;
        f2.slot = s.nextSlot++;
        s.lambda.resize(s.nextSlot);
        const V4 t1 = (V4::splat(1.0f) / sqrt4(dot4(t0, t0))) * t0;
        const V4 t2 = cross4(n, t1);
        const V4 delta = (k.fb.com + rB) - (k.fa.com + rA);

        for (auto [f, tf] : {std::pair{&f1, t1}, std::pair{&f2, t2}}) {
            f->body = k.ia;
            f->other = k.ib;
            f->bias = frictionBias(delta, tf);
            f->jl = tf;
            f->jaA = cross4(rA, tf);
            f->jaB = cross4(tf, rB);
            f->mu = k.mu;
            f->normalSlot = nr.slot;
        }

        s.lambda[nr.slot] = V4::splat(p.impulse);
        nr.body = k.ia;
        nr.other = k.ib;
        normalRow2(nr, k, rA, rB, n, un.sumYXZ());
        nr.patch = nullptr;
    }
}

void setupContactPatch2(Manifold& m, const ContactConstants& c, SolverState& s, SolverRows& rows) {
    const Common2 k = common2(m, c);
    PatchRow2& patch = rows.patches2.emplace_back();
    patch.body = k.ia;
    patch.other = k.ib;
    patch.slot = s.nextSlot++;
    s.lambda.resize(s.nextSlot);
    V4 sum{0, 0, 0, 0};
    std::vector<V4> arms(m.count);
    for (u32 i = 0; i < m.count; i++) {
        ManifoldPoint& p = m.points[i];
        NormalRow2& nr = rows.normals2.emplace_back();
        nr.body = k.ia;
        nr.other = k.ib;
        nr.slot = s.nextSlot++;
        s.lambda.resize(s.nextSlot);
        p.rowSlot = nr.slot;
        const V4 d = V4::from(p.localA) - k.comA;
        arms[i] = d;
        const V4 rA = arm(k.fa.r, d);
        const V4 rB = arm(k.fb.r, V4::from(p.localB) - k.comB);
        const V4 u = (cross4(k.wB, rB) + k.vB) - (cross4(k.wA, rA) + k.vA);
        const V4 l0 = V4::splat(p.impulse);

        sum = l0 + sum;
        s.lambda[nr.slot] = l0;
        const V4 n = V4::from(p.normal);
        normalRow2(nr, k, rA, rB, n, dot4(n, u));
        nr.patch = &patch;
    }

    // The patch: as for one body, about the centroid of A's points, the sliding the one of A's
    // centroid point relative to B's
    const V4 n0 = V4::from(m.points[0].normal);
    V4 centroidSum{0, 0, 0, 0}, num{0, 0, 0, 0};
    std::vector<V4> world(m.count);

    for (u32 i = 0; i < m.count; i++) {
        num = num + V4::splat(1.0f);
        world[i] = k.fa.com + arm(k.fa.r, arms[i]);
        centroidSum = centroidSum + world[i];
    }

    const V4 inv = (V4::splat(1.0f) / num).masked();
    const V4 centre = inv * centroidSum;
    V4 spread{0, 0, 0, 0};

    for (u32 i = 0; i < m.count; i++) {
        const V4 g = world[i] - centre;
        spread = spread + sqrt4(dot4(g, g));
    }

    const V4 rcA = centre - k.fa.com;
    const V4 rcB = centre - k.fb.com;
    const V4 radius = max4(spread, V4::splat(0.001f)) * inv;
    const V4 negN = -n0;
    const V4 rel = (cross4(k.wA, rcA) + k.vA) - (cross4(k.wB, rcB) + k.vB);
    V4 t1 = cross4(negN, rel);

    auto small = [](V4 t) {
        const V4 a = abs4(t);
        return a.x < 0.001f && a.y < 0.001f && a.z < 0.001f;
    };

    if (small(t1)) {
        t1 = cross4(negN, V4{1, 0, 0, 0});
        if (small(t1)) t1 = cross4(negN, V4{0, 1, 0, 0});
    }

    t1 = t1 * (V4::splat(1.0f) / sqrt4(dot4(t1, t1)));
    const V4 t2 = cross4(negN, t1);
    const V4 twist = negN * radius;
    patch.s = transpose({t1, t2, V4{0, 0, 0, 0}});
    patch.ta = transpose({cross4(rcA, t1), cross4(rcA, t2), twist});
    patch.tb = transpose({cross4(rcB, -t1), cross4(rcB, -t2), -twist});
    patch.mu = k.mu;
    patch.sum = sum;
}

}  // namespace LyN::MotionLibrary
