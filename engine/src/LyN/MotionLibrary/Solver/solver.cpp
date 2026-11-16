#include "MotionLibrary/Solver/solver.h"

#include "CRuntime/Libm.h"
#include "MotionLibrary/body.h"
#include "MotionLibrary/Joints/constraint.h"
#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Joints/joint_rows.h"
#include "MotionLibrary/Solver/island.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Solver/solver_contacts.h"
#include "MotionLibrary/Solver/solver_rows.h"
#include "MotionLibrary/world_desc.h"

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

}  // namespace LyN::MotionLibrary
