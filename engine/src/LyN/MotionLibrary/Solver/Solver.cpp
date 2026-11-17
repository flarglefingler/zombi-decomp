#include "MotionLibrary/Solver/Solver.h"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/Solver/Islands.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// Solver (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   solver.cpp                        (no class of its own)
//   solver_contacts.cpp               (no class of its own)
//   solver_rows.cpp                   (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// 0x90D210: per body M = Rᵀ·Iinv·R (0x90A980, then 0x88C560; zero for a keyframed body) and the
// inverse mass (0 keyframed); V = (v, ω), for a body that isn't keyframed with gravity·h added
// (none when it ignores gravity) and the damping factors powf(1 − d, h) applied
void initBodies(const Island& island, f32 h, V4 gravity, SolverState& s) {
    const size_t n = island.bodies.size();
    s.invInertia.resize(n);
    s.invMass.resize(n);
    s.linear.resize(n);
    s.angular.resize(n);
    for (size_t i = 0; i < n; i++) {
        const auto& b = static_cast<const RigidBody&>(*island.bodies[i]);
        const bool keyframed = b.keyframed();
        const Matrix3 zero{};
        const Matrix3& local = keyframed ? zero : b.inverseInertia();
        const M34 iinv{V4::from(local.row[0]), V4::from(local.row[1]), V4::from(local.row[2])};
        const Transform& t = b.transform();
        const M34 r{V4::from(t.x), V4::from(t.y), V4::from(t.z)};

        // 0x90A980: row_i = (Iinv.r1·R[1][i] + Iinv.r0·R[0][i]) + Iinv.r2·R[2][i] (Rᵀ·Iinv)
        const M34 rt = transpose(r);
        const M34 ti = {mulRows(iinv, rt.r0), mulRows(iinv, rt.r1), mulRows(iinv, rt.r2)};
        s.invInertia[i] = mulBA(r, ti);
        V4 v = V4::from(b.linearVelocity), w = V4::from(b.angularVelocity);
        if (!keyframed) {
            const V4 g = b.gravityDisabled() ? V4{0, 0, 0, 0} : gravity;
            const V4 vg = g * V4::splat(h) + v;
            V4 f = V4::splat(1.0f);

            if (h != 0.0f) {
                const f32 d[4] = {b.linearDamping[0], b.linearDamping[1], b.linearDamping[2], b.angularDamping};
                f = {LyN::CRuntime::libm_sse2_powf(1.0f - d[0], h), LyN::CRuntime::libm_sse2_powf(1.0f - d[1], h),
                     LyN::CRuntime::libm_sse2_powf(1.0f - d[2], h), LyN::CRuntime::libm_sse2_powf(1.0f - d[3], h)};
            }

            v = f * vg;
            w = f.wwww() * w;
        }

        s.linear[i] = v;
        s.angular[i] = w;
        s.invMass[i] = V4::splat(keyframed ? 0.0f : b.inverseMass());
    }
}

}  // namespace

void solveIsland(Island& island, f32 h, const WorldDesc& desc) {
    SolverState s;
    SolverRows rows;
    ContactConstants c;

    c.invH = 1.0f / h;
    c.baumgarte = desc.contactBaumgarte;
    c.allowedPenetration = desc.allowedPenetration;
    c.restitutionCut = desc.restitutionCut;
    initBodies(island, h, V4::from(desc.gravity), s);

    // 0x90D4C0: the contact rows, record by record, manifold by manifold
    for (ContactRecord* r : island.pairs) {
        if (!(r->flags & ContactRecord::AnyActive)) continue;
        const bool twoBodies = r->bodyB->proxy.movable();
        for (ContactRecord::Slot& slot : r->manifolds) {
            Manifold& m = *slot.manifold;
            if (!(m.flags & Manifold::Active)) continue;
            const bool patch = (desc.frictionModel & 3) == 0 && 1 < m.count;
            if (twoBodies)
                patch ? setupContactPatch2(m, c, s, rows) : setupContactPoints2(m, c, s, rows);
            else
                patch ? setupContactPatch(m, c, s, rows) : setupContactPoints(m, c, s, rows);
        }
    }

    // 0x90D470: the joints' rows (0x909E40 by kind), the solver's flags now the velocity pass's
    // (S+0x34: 0x8000000 set, 0x10000000 clear: the joints' factor 0.4), for each joint whose
    // bodies are enabled. [I] Over a copy of the list: a motor's wake (event 2) could move a body
    // (docs/deviations.md T55 (5))
    JointRowContext jc{s, rows, c.invH, h, V4::splat(0.4f), c.allowedPenetration};
    const std::vector<Constraint*> joints = island.constraints;
    for (Constraint* j : joints) {
        if (!j->bodyA->enabled() || (j->bodyB && !j->bodyB->enabled())) continue;
        j->setupRows(jc);
    }

    // 0x932C60 once, then 0x9331E0 per velocity iteration, type by type: the motors' 3D blocks
    // (13, 12), the limits (9, 8), the anchors (11, 10), the bounded motors (15, 14), the hinges
    // (23, 22), the CCD contacts' rows (3, 2: a normal row's prepare and solve, 0x933760 / 0x951A60,
    // 0x933C20 / 0x934050), the contacts' normals (1, 0), patches (5, 4) and frictions (7, 6). Types
    // 16–21 (6-DOF) and 24 (callbacks) have no rows here
    auto each = [&](auto&& f) {
        for (BlockRow2& r : rows.motors3_2) f(r);
        for (BlockRow& r : rows.motors3) f(r);
        for (NormalRow2& r : rows.limits2) f(r);
        for (NormalRow& r : rows.limits) f(r);
        for (BlockRow2& r : rows.anchors2) f(r);
        for (BlockRow& r : rows.anchors) f(r);
        for (BoundedRow2& r : rows.motors2) f(r);
        for (BoundedRow& r : rows.motors) f(r);
        for (HingeRow2& r : rows.hinges2) f(r);
        for (HingeRow& r : rows.hinges) f(r);
        for (NormalRow2& r : rows.ccd2) f(r);
        for (NormalRow& r : rows.ccd) f(r);
        for (NormalRow2& r : rows.normals2) f(r);
        for (NormalRow& r : rows.normals) f(r);
        for (PatchRow2& r : rows.patches2) f(r);
        for (PatchRow& r : rows.patches) f(r);
        for (FrictionRow2& r : rows.frictions2) f(r);
        for (FrictionRow& r : rows.frictions) f(r);
    };

    each([&](auto& r) { prepareRow(r, s); });
    for (u32 it = 0; it < desc.velocityIterations; it++) each([&](auto& r) { solveRow(r, s); });

    // 0x90D170: each point's normal impulse kept (0 without the warm start)
    for (ContactRecord* r : island.pairs) {
        if (!(r->flags & ContactRecord::AnyActive)) continue;
        for (ContactRecord::Slot& slot : r->manifolds) {
            Manifold& m = *slot.manifold;
            if (!(m.flags & Manifold::Active)) continue;
            for (u32 i = 0; i < m.count; i++) {
                ManifoldPoint& p = m.points[i];
                p.impulse = desc.warmStart ? s.lambda[p.rowSlot].x : 0.0f;
            }
        }
    }

    // 0x90D0E0
    for (size_t i = 0; i < island.bodies.size(); i++) {
        auto& b = static_cast<RigidBody&>(*island.bodies[i]);
        b.linearVelocity = s.linear[i].xyz();
        b.angularVelocity = s.angular[i].xyz();
    }

    // The position pass (desc +0x2A iterations: 0 in both worlds, motion_library.md 2.2) is off
    island.finish(h, desc.deactivation, desc.sleepDuration, desc.sleepLinearVelocity, desc.sleepAngularVelocity);
}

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

namespace {

// 0x951A60: K = (M·Ja)·Ja + (invm·Jl)·Jl (summed (y + x) + z each, angular first), Meff = 1/(−K)
// splat; the warm start V += (Jl·invm)·λ0, ω += (M·Ja)·λ0
template <typename Row>
void prepare1D(Row& r, SolverState& s) {
    const M34& m = s.invInertia[r.body];
    const V4 invm = s.invMass[r.body];
    const V4 lin = r.jl * (invm * r.jl);
    const V4 ang = mulRows(m, r.ja) * r.ja;
    const V4 k = ang.sumYXZ() + lin.sumYXZ();

    r.meff = V4::splat((V4::splat(1.0f) / -k).x);
    const V4 l0 = s.lambda[r.slot];
    s.linear[r.body] = l0 * (r.jl * invm) + s.linear[r.body];
    s.angular[r.body] = l0 * mulRows(m, r.ja) + s.angular[r.body];
}

// J·V for a 1D row: (ω·Ja) + (Jl·v), each summed (y + x) + z, splat
template <typename Row>
V4 jv1D(const Row& r, const SolverState& s) {
    const V4 lin = r.jl * s.linear[r.body];
    const V4 ang = s.angular[r.body] * r.ja;
    return V4::splat((ang.sumYXZ() + lin.sumYXZ()).x);
}

template <typename Row>
void apply1D(const Row& r, SolverState& s, V4 delta) {
    s.linear[r.body] = (r.jl * s.invMass[r.body]) * delta + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], r.ja) * delta + s.angular[r.body];
}

// 0x953C30: the patch's J·V, lane by lane (the transposed rows through v and ω)
V4 jvPatch(const PatchRow& r, const SolverState& s) {
    return mulRows(r.s, s.linear[r.body]) + mulRows(r.t, s.angular[r.body]);
}

// The patch's impulse into the body: v += Sᵀ(invm·Δ), ω += M·(Tᵀ·Δ), the transposed sums (y + x) + z
void applyPatch(const PatchRow& r, SolverState& s, V4 delta) {
    const V4 w = s.invMass[r.body] * delta;
    s.linear[r.body] = rowDots(r.s, w) + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.t, delta)) + s.angular[r.body];
}

// A two-body 1D row's impulse Δ: vA += (invmA·Jl)·Δ, ωA += (MA·JaA)·Δ, vB += (invmB·−Jl)·Δ,
// ωB += (MB·JaB)·Δ
template <typename Row>
void apply2D(const Row& r, SolverState& s, V4 delta) {
    const V4 la = s.invMass[r.body] * r.jl;
    const V4 aa = mulRows(s.invInertia[r.body], r.jaA);
    const V4 lb = s.invMass[r.other] * -r.jl;
    const V4 ab = mulRows(s.invInertia[r.other], r.jaB);

    s.linear[r.body] = la * delta + s.linear[r.body];
    s.angular[r.body] = aa * delta + s.angular[r.body];
    s.linear[r.other] = lb * delta + s.linear[r.other];
    s.angular[r.other] = ab * delta + s.angular[r.other];
}

// The two bodies' patch impulse (0x9532D0's warm start, 0x953CB0): vA += Sᵀ(invmA·Δ),
// ωA += MA·(TAᵀ·Δ), vB += −Sᵀ(invmB·Δ), ωB += MB·(TBᵀ·Δ)
void applyPatch2(const PatchRow2& r, SolverState& s, V4 delta) {
    s.linear[r.body] = s.linear[r.body] + rowDots(r.s, s.invMass[r.body] * delta);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, delta)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] + -rowDots(r.s, s.invMass[r.other] * delta);
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.tb, delta)) + s.angular[r.other];
}

// 0x953B30: ((S·vA + TA·ωA) − S·vB) + TB·ωB
V4 jvPatch2(const PatchRow2& r, const SolverState& s) {
    return ((mulRows(r.s, s.linear[r.body]) + mulRows(r.ta, s.angular[r.body])) - mulRows(r.s, s.linear[r.other])) +
           mulRows(r.tb, s.angular[r.other]);
}

}  // namespace

void prepareRow(NormalRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(FrictionRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(PatchRow& r, SolverState& s) {
    const V4 invm = s.invMass[r.body];
    const M34 diag{V4{1, 0, 0, 0} * invm, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm};

    // K = T·M·Tᵀ + S·invm·Sᵀ (0x88C560 twice for each), its third row and column cleared
    const M34 lin = mulBA(mulBA(r.s, diag), transpose(r.s));
    const M34 ang = mulBA(mulBA(r.t, s.invInertia[r.body]), transpose(r.t));
    M34 k{ang.r0 + lin.r0, ang.r1 + lin.r1, ang.r2 + lin.r2};
    const V4 keep{1, 1, 0, 0};

    k.r0 = keep * k.r0;
    k.r1 = keep * k.r1;
    k.r2 = V4{0, 0, 1, 0} * k.r2;

    // The twist's term kept apart: the row (0, 0, ±invm, 0) to invert, then (0, 0, 1/|K22|, 0)
    const V4 inv = V4::splat(1.0f) / sqrt4(dot4(k.r2, k.r2));
    k.r2 = (inv * k.r2) * invm;
    k = inverse3(k);
    k.r2 = inv * V4{0, 0, 1, 0};
    r.k = k;
    r.sum = V4::splat(0.0f);
    applyPatch(r, s, s.lambda[r.slot]);
}

void prepareRow(NormalRow2& r, SolverState& s) {
    // K = (angA + invmA·|Jl|²) + (angB + invmB·|Jl|²), Meff = −(1/K) splat
    const V4 l2 = (r.jl * r.jl).sumYXZ();
    const V4 angA = mulRows(s.invInertia[r.body], r.jaA) * r.jaA;
    const V4 angB = mulRows(s.invInertia[r.other], r.jaB) * r.jaB;
    const V4 k = (angA.sumYXZ() + s.invMass[r.body] * l2) + (angB.sumYXZ() + s.invMass[r.other] * l2);

    r.meff = -V4::splat((V4::splat(1.0f) / k).x);
    const V4 l0 = s.lambda[r.slot];
    apply2D(r, s, l0);
}

template <typename Row>
void prepare2D(Row& r, SolverState& s) {
    // 0x951670: K = ((angA + linA) + linB) + angB, Meff = 1/(−K) splat
    const V4 linA = r.jl * (s.invMass[r.body] * r.jl);
    const V4 linB = r.jl * (s.invMass[r.other] * r.jl);
    const V4 angA = mulRows(s.invInertia[r.body], r.jaA) * r.jaA;
    const V4 angB = mulRows(s.invInertia[r.other], r.jaB) * r.jaB;
    const V4 k = ((angA.sumYXZ() + linA.sumYXZ()) + linB.sumYXZ()) + angB.sumYXZ();

    r.meff = V4::splat((V4::splat(1.0f) / -k).x);
    apply2D(r, s, s.lambda[r.slot]);
}

void prepareRow(FrictionRow2& r, SolverState& s) { prepare2D(r, s); }

void prepareRow(PatchRow2& r, SolverState& s) {
    auto diag = [](V4 invm) { return M34{V4{1, 0, 0, 0} * invm, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm}; };
    auto add = [](const M34& a, const M34& b) { return M34{a.r0 + b.r0, a.r1 + b.r1, a.r2 + b.r2}; };

    // K = ((TA·MA·TAᵀ + S·invmA·Sᵀ) + S·invmB·Sᵀ) + TB·MB·TBᵀ (0x88C560 twice for each)
    M34 k = mulBA(mulBA(r.s, diag(s.invMass[r.body])), transpose(r.s));
    k = add(mulBA(mulBA(r.ta, s.invInertia[r.body]), transpose(r.ta)), k);
    k = add(k, mulBA(mulBA(r.s, diag(s.invMass[r.other])), transpose(r.s)));
    k = add(k, mulBA(mulBA(r.tb, s.invInertia[r.other]), transpose(r.tb)));
    const V4 keep{1, 1, 0, 0};
    k.r0 = keep * k.r0;
    k.r1 = keep * k.r1;
    k.r2 = V4{0, 0, 1, 0} * k.r2;

    // The twist's term kept apart, as for one body, with both inverse masses
    const V4 inv = V4::splat(1.0f) / sqrt4(dot4(k.r2, k.r2));
    k.r2 = (s.invMass[r.body] + s.invMass[r.other]) * (inv * k.r2);
    k = inverse3(k);
    k.r2 = inv * V4{0, 0, 1, 0};
    r.k = k;
    r.sum = V4::splat(0.0f);
    applyPatch2(r, s, s.lambda[r.slot]);
}

void solveRow(NormalRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    const V4 x = jv1D(r, s) + r.bias;
    const V4 l = max4(r.meff * x + old, V4::splat(0.0f));

    apply1D(r, s, l - old);
    if (r.patch) r.patch->sum = r.patch->sum + l;
    s.lambda[r.slot] = l;
}

void solveRow(FrictionRow& r, SolverState& s) {
    const V4 limit = r.mu * s.lambda[r.normalSlot];
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(min4(-jv1D(r, s) * r.meff + old, limit), -limit);

    apply1D(r, s, old - l);
    s.lambda[r.slot] = l;
}

void solveRow(NormalRow2& r, SolverState& s) {
    // ((linB + linA) + (angB + angA)) splat, plus the bias
    const V4 linA = s.linear[r.body] * r.jl;
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = -r.jl * s.linear[r.other];
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 x = V4::splat(((linB.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + angA.sumYXZ())).x) + r.bias;
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(r.meff * x + old, V4::splat(0.0f));

    apply2D(r, s, l - old);
    if (r.patch) r.patch->sum = l + r.patch->sum;
    s.lambda[r.slot] = l;
}

void solveRow(FrictionRow2& r, SolverState& s) {
    // ((angA + linA) + (angB + linB)) splat
    const V4 limit = r.mu * s.lambda[r.normalSlot];
    const V4 linA = r.jl * s.linear[r.body];
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = s.linear[r.other] * -r.jl;
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 jv = V4::splat(((angA.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + linB.sumYXZ())).x);
    const V4 old = s.lambda[r.slot];
    const V4 l = max4(min4(-jv * r.meff + old, limit), -limit);

    apply2D(r, s, old - l);
    s.lambda[r.slot] = l;
}

void solveRow(PatchRow2& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    V4 l = -mulRows(r.k, jvPatch2(r, s)) + old;
    const V4 len = sqrt4(dot4(l, l));
    const V4 limit = r.mu * r.sum;

    r.sum = V4::splat(0.0f);
    if (limit.x < len.x && limit.y < len.y && limit.z < len.z) l = l * (limit / len);
    const V4 delta = l - old;
    applyPatch2(r, s, delta);
    s.lambda[r.slot] = old + delta;
}

void solveRow(PatchRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];
    const V4 limit = r.mu * r.sum;
    r.sum = V4::splat(0.0f);
    V4 l = old + mulRows(r.k, -jvPatch(r, s));
    const V4 len = sqrt4(dot4(l, l));
    if (limit.x < len.x && limit.y < len.y && limit.z < len.z) l = l * (limit / len);
    const V4 delta = l - old;
    applyPatch(r, s, delta);
    s.lambda[r.slot] = old + delta;
}

// --- the joints' rows --------------------------------------------------------------------------

namespace {

M34 diagonal(V4 invm) { return {invm * V4{1, 0, 0, 0}, V4{0, 1, 0, 0} * invm, V4{0, 0, 1, 0} * invm}; }
M34 sum(const M34& a, const M34& b) { return {a.r0 + b.r0, a.r1 + b.r1, a.r2 + b.r2}; }

// J·M·Jᵀ through 0x88C560 twice (mulBA(J, M), then with Jᵀ)
M34 sandwich(const M34& j, const M34& m) { return mulBA(mulBA(j, m), transpose(j)); }

// The bias's three lanes, w cleared (MOVSS of a zero, SHUFPS 0x24)
V4 bias3(V4 b) { return {b.x, b.y, b.z, 0}; }

// A bounded row's bias with its lane w replaced by x (MOVSS of itself, SHUFPS 0x24)
V4 biasX(V4 b) { return {b.x, b.y, b.z, b.x}; }

// M·v as (r0·v.x + r1·v.y) + r2·v.z (the same values as mulRows)
V4 mulM(const M34& m, V4 v) { return (m.r0 * v.xxxx() + m.r1 * v.yyyy()) + m.r2 * v.zzzz(); }

// The hinge's angular K⁻¹ (0x950230, 0x94FB10): diag(0, 1/k1, 1/k2), each inverse masked
M34 angularInverse(V4 k1, V4 k2) {
    const V4 i1 = (V4::splat(1.0f) / k1).masked();
    const V4 i2 = (V4::splat(1.0f) / k2).masked();
    return {V4{0, 0, 0, 0}, V4{0, i1.x, 0, 0}, V4{0, 0, i2.x, 0}};
}

}  // namespace

void prepareRow(BlockRow& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invm = s.invMass[r.body];
    const M34& m = s.invInertia[r.body];

    r.k = inverse3(sum(diagonal(invm), sandwich(r.ja, m)));
    s.linear[r.body] = invm * l0 + s.linear[r.body];
    s.angular[r.body] = mulRows(m, rowDots(r.ja, l0)) + s.angular[r.body];
}

void prepareRow(BlockRow2& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invmA = s.invMass[r.body], invmB = s.invMass[r.other];
    const M34& ma = s.invInertia[r.body];
    const M34& mb = s.invInertia[r.other];
    M34 k = sum(sandwich(r.jaA, ma), diagonal(invmA));

    k = sum(diagonal(invmB), k);
    r.k = inverse3(sum(sandwich(r.jaB, mb), k));
    s.linear[r.body] = s.linear[r.body] + invmA * l0;
    s.angular[r.body] = mulRows(ma, rowDots(r.jaA, l0)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - invmB * l0;
    s.angular[r.other] = mulRows(mb, rowDots(r.jaB, l0)) + s.angular[r.other];
}

void prepareRow(BoundedRow& r, SolverState& s) { prepare1D(r, s); }

void prepareRow(BoundedRow2& r, SolverState& s) { prepare2D(r, s); }

void prepareRow(HingeRow& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invm = s.invMass[r.body];
    const M34& m = s.invInertia[r.body];

    r.k = inverse3(sum(diagonal(invm), sandwich(r.ja, m)));

    // The two angular rows' axes: TA's columns 1 and 2
    const M34 cols = transpose(r.ta);
    const f32 k1 = (cols.r1 * mulM(m, cols.r1)).hsumYXZ() + 0.0f;
    const f32 k2 = (cols.r2 * mulM(m, cols.r2)).hsumYXZ() + 0.0f;

    r.kAng = angularInverse(V4::splat(k1), V4::splat(k2));
    s.linear[r.body] = s.linear[r.body] + invm * l0;
    s.angular[r.body] = mulRows(m, rowDots(r.ja, l0)) + s.angular[r.body];
    s.angular[r.body] = mulRows(m, rowDots(r.ta, r.lambdaAng)) + s.angular[r.body];
}

void prepareRow(HingeRow2& r, SolverState& s) {
    const V4 l0 = s.lambda[r.slot];
    const V4 invmA = s.invMass[r.body], invmB = s.invMass[r.other];
    const M34& ma = s.invInertia[r.body];
    const M34& mb = s.invInertia[r.other];
    M34 k = sum(sandwich(r.jaA, ma), diagonal(invmA));

    k = sum(diagonal(invmB), k);
    r.k = inverse3(sum(sandwich(r.jaB, mb), k));
    const M34 colsA = transpose(r.ta), colsB = transpose(r.tb);
    const f32 sa = (colsA.r1 * mulM(ma, colsA.r1)).hsumYXZ() + 0.0f;
    const f32 ta = (colsA.r2 * mulM(ma, colsA.r2)).hsumYXZ() + 0.0f;
    const f32 sb = (colsB.r1 * mulM(mb, colsB.r1)).hsumYXZ();
    const f32 tb = (colsB.r2 * mulM(mb, colsB.r2)).hsumYXZ();

    r.kAng = angularInverse(V4::splat(sa + sb), V4::splat(ta + tb));
    s.linear[r.body] = s.linear[r.body] + invmA * l0;
    s.angular[r.body] = mulRows(ma, rowDots(r.jaA, l0)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - invmB * l0;
    s.angular[r.other] = mulRows(mb, rowDots(r.jaB, l0)) + s.angular[r.other];
    s.angular[r.body] = mulRows(ma, rowDots(r.ta, r.lambdaAng)) + s.angular[r.body];
    s.angular[r.other] = mulRows(mb, rowDots(r.tb, r.lambdaAng)) + s.angular[r.other];
}

void solveRow(BlockRow& r, SolverState& s) {
    // Δ = clamp(−K⁻¹·(b + (Ja·ω + v)), ±b.w); λ += Δ
    const V4 old = s.lambda[r.slot];
    const V4 bound = r.bias.wwww();
    const V4 x = bias3(r.bias) + (mulRows(r.ja, s.angular[r.body]) + s.linear[r.body]);
    const V4 d = max4(min4(bound, -mulRows(r.k, x)), -bound);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ja, d)) + s.angular[r.body];
    s.lambda[r.slot] = old + d;
}

void solveRow(BlockRow2& r, SolverState& s) {
    // 0x952E20: J·V = ((JA·ωA + vA) − vB) + JB·ωB
    const V4 old = s.lambda[r.slot];
    const V4 jv = ((mulRows(r.jaA, s.angular[r.body]) + s.linear[r.body]) - s.linear[r.other]) +
                  mulRows(r.jaB, s.angular[r.other]);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, -mulRows(r.k, bias3(r.bias) + jv)), -bound);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.jaA, d)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - s.invMass[r.other] * d;
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.jaB, d)) + s.angular[r.other];
    s.lambda[r.slot] = old + d;
}

void solveRow(BoundedRow& r, SolverState& s) {
    // Δ = clamp((Meff·(b' + J·V) + λ) − λ, ±b.w): the bound applies to each iteration's impulse
    const V4 old = s.lambda[r.slot];
    const V4 lin = r.jl * s.linear[r.body];
    const V4 ang = r.ja * s.angular[r.body];
    const V4 x = biasX(r.bias) + V4::splat((lin.sumYXZ() + ang.sumYXZ()).x);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, (r.meff * x + old) - old), -bound);

    apply1D(r, s, d);
    s.lambda[r.slot] = old + d;
}

void solveRow(BoundedRow2& r, SolverState& s) {
    // Δ = clamp(Meff·(b' + J·V), ±b.w), J·V = (angA + linA) + (angB + linB)
    const V4 old = s.lambda[r.slot];
    const V4 linA = r.jl * s.linear[r.body];
    const V4 angA = r.jaA * s.angular[r.body];
    const V4 linB = s.linear[r.other] * -r.jl;
    const V4 angB = r.jaB * s.angular[r.other];
    const V4 x = biasX(r.bias) + V4::splat(((angA.sumYXZ() + linA.sumYXZ()) + (angB.sumYXZ() + linB.sumYXZ())).x);
    const V4 bound = r.bias.wwww();
    const V4 d = max4(min4(bound, r.meff * x), -bound);

    apply2D(r, s, d);
    s.lambda[r.slot] = old + d;
}

void solveRow(HingeRow& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];

    // The anchor: Δ = −K⁻¹·((Ja·ω + v) + b)
    const V4 x = (mulM(r.ja, s.angular[r.body]) + s.linear[r.body]) + r.bias;
    const V4 d = -mulRows(r.k, x);
    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ja, d)) + s.angular[r.body];
    const V4 l = old + d;

    // The axis: Δa = −K⁻¹·(TA·ω + b), on ω only
    const V4 y = mulM(r.ta, s.angular[r.body]) + r.biasAng;
    const V4 da = -mulRows(r.kAng, y);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, da)) + s.angular[r.body];
    r.lambdaAng = da + r.lambdaAng;
    s.lambda[r.slot] = l;
}

void solveRow(HingeRow2& r, SolverState& s) {
    const V4 old = s.lambda[r.slot];

    // 0x9506D0: ((JA·ωA + vA) − vB) + JB·ωB
    const V4 jv = ((mulRows(r.jaA, s.angular[r.body]) + s.linear[r.body]) - s.linear[r.other]) +
                  mulRows(r.jaB, s.angular[r.other]);
    const V4 d = -mulRows(r.k, r.bias + jv);

    s.linear[r.body] = s.invMass[r.body] * d + s.linear[r.body];
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.jaA, d)) + s.angular[r.body];
    s.linear[r.other] = s.linear[r.other] - s.invMass[r.other] * d;
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.jaB, d)) + s.angular[r.other];
    const V4 l = d + old;

    // 0x9505F0: TB·ωB + TA·ωA
    const V4 jva = mulRows(r.tb, s.angular[r.other]) + mulRows(r.ta, s.angular[r.body]);
    const V4 da = -mulRows(r.kAng, r.biasAng + jva);
    s.angular[r.body] = mulRows(s.invInertia[r.body], rowDots(r.ta, da)) + s.angular[r.body];
    s.angular[r.other] = mulRows(s.invInertia[r.other], rowDots(r.tb, da)) + s.angular[r.other];
    r.lambdaAng = da + r.lambdaAng;
    s.lambda[r.slot] = l;
}

}  // namespace LyN::MotionLibrary
