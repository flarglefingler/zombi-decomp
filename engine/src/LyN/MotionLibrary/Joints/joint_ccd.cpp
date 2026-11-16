#include "MotionLibrary/Joints/joint_ccd.h"

#include "MotionLibrary/body.h"
#include "MotionLibrary/Joints/joint_rows.h"
#include "MotionLibrary/RigidBody.h"

namespace LyN::MotionLibrary {

CcdConstraint::CcdConstraint(Body& body, Body& hit, Vec3 point, Vec3 n, f32 separation) : Constraint(body, &hit) {
    // 0x918AD0: P (w cleared), N and d as the pass hands them (0x90E4F0 masks the vectors, the
    // distance is splat); with `body` first the normal is −N, B = the hit body's point is P and A's
    // is P + N·d; swapped (the hit body first) the normal is N, A's point P and B's P + N·d
    const V4 p = V4::from(point), nn = V4::from(n);
    const V4 away = p + nn * V4::splat(separation);
    if (!swapped) {
        normal = -nn;
        pointA = away;
        pointB = p;
    } else {
        normal = nn;
        pointA = p;
        pointB = away;
    }

    // Into the bodies' frames (0x918B62): each row of the rotation dotted with the point less the
    // translation, (y + x) + z
    auto local = [](const Body& b, V4 world) {
        const Transform& t = b.transform();
        const M34 r{V4::from(t.x), V4::from(t.y), V4::from(t.z)};
        return rowDots(r, world - V4::from(t.t));
    };

    pointA = local(*bodyA, pointA);
    pointB = local(*bodyB, pointB);
}

namespace {

// 0x90A210: the body's rotation rows and its centre of mass in the world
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

}  // namespace

void CcdConstraint::setupRows(JointRowContext& c) {
    // 0x937120: the contact point on each body; A's arm rA from its centre of mass, B's (a moving
    // body) rB; the gap Δ = (B's point) − (A's point); the relative velocity u; the row
    //   bias = ((Δ·−n) + allowed penetration)·−(1/h), with no restitution (the contacts' bias with the
    //   restitution 0 and its cut 0: 0x937543's selects), Jl = −n, JaA = (Δ/2 + rA) × −n, and for a
    //   moving B JaB = −n × (rB − Δ/2). A static B is type 2 and takes the next slot of S+0xA4, a moving
    //   one type 3 (S+0xA8); the slot is the next λ block (S+0x178), zeroed; the patch pointer null.
    SolverState& s = c.s;
    const auto& a = static_cast<const RigidBody&>(*bodyA);
    const bool bMoves = bodyB->proxy.movable();
    const MassFrame fa = massFrame(a);
    const V4 vA = V4::from(a.linearVelocity), wA = V4::from(a.angularVelocity);
    const V4 comA = V4::from(a.localCenterOfMass());
    const V4 rA = mulRows(fa.r, pointA - comA);
    const V4 negInvH = V4::splat(-c.invH);
    const V4 pen = V4::splat(c.allowedPenetration);
    V4 pointVelB{0, 0, 0, 0};
    V4 pointB_world;
    V4 rB;

    if (bMoves) {
        const auto& b = static_cast<const RigidBody&>(*bodyB);
        const MassFrame fb = massFrame(b);
        rB = mulRows(fb.r, pointB - V4::from(b.localCenterOfMass()));
        pointVelB = cross4(V4::from(b.angularVelocity), rB) + V4::from(b.linearVelocity);
        pointB_world = fb.com + rB;
    } else {
        const Frame fb = Frame::from(bodyB->transform());
        pointB_world = fb.t + mulRows(fb.rotation(), pointB);
    }

    const V4 u = pointVelB - (cross4(wA, rA) + vA);
    const V4 delta = pointB_world - (fa.com + rA);
    const V4 half = V4::splat(0.5f) * delta;
    const V4 n = normal;
    const V4 negN = -n;
    const V4 depth = dot4(delta, negN);
    const V4 vn = dot4(n, u);
    const V4 baum = (depth + pen) * negInvH;
    const V4 zero = V4::splat(0.0f);
    const V4 rest = selectLess(vn - zero, zero, vn * zero, zero);
    const V4 bias = selectLess(abs4(baum) - abs4(rest), zero, rest, baum);
    const u32 slot = s.nextSlot++;

    s.lambda.resize(s.nextSlot);
    if (bMoves) {
        NormalRow2& r = c.rows.ccd2.emplace_back();
        r.body = a.islandSlot;
        r.other = bodyB->islandSlot;
        r.slot = slot;
        r.bias = bias;
        r.jl = negN;
        r.jaA = cross4(half + rA, negN);
        r.jaB = cross4(negN, rB - half);
        r.patch = nullptr;
    } else {
        NormalRow& r = c.rows.ccd.emplace_back();
        r.body = a.islandSlot;
        r.other = bodyB->islandSlot;
        r.slot = slot;
        r.bias = bias;
        r.jl = negN;
        r.ja = cross4(half + rA, negN);
        r.patch = nullptr;
    }
}

}  // namespace LyN::MotionLibrary
