#include "MotionLibrary/Joints/JointRows.h"

#include <cmath>
#include <limits>

#include "CRuntime/Libm.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/RigidBody.h"

// JointRows (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   joint_rows.cpp                    (no class of its own)
//   joint_ccd.cpp                     (no class of its own)

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kMax = std::numeric_limits<f32>::max();  // 0xCB2290

// A point's arm from the centre of mass: (r0·d.x + r1·d.y) + r2·d.z
V4 arm(const Frame& f, V4 d) { return (f.r0 * d.xxxx() + f.r1 * d.yyyy()) + f.r2 * d.zzzz(); }

V4 withW(V4 v, f32 w) { return {v.x, v.y, v.z, w}; }

u32 nextSlot(JointRowContext& c) {
    const u32 slot = c.s.nextSlot++;
    c.s.lambda.resize(c.s.nextSlot);
    return slot;
}

// A rotation's quaternion normalised by 1/√(((y² + x²) + z²) + w²)
Quaternion unitQuaternion(const Matrix3& m) {
    const Quaternion q = quaternionOf(m);
    const f32 n = ((q.y * q.y + q.x * q.x) + q.z * q.z) + q.w * q.w;
    const f32 inv = 1.0f / std::sqrt(n);

    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

// asin of v clamped to [−1, 1] (−1 when −1 − v ≥ 0, then 1 when 1 − v < 0)
f32 clampedAsin(f32 v) {
    f32 c = (-1.0f - v >= 0.0f) ? -1.0f : v;
    if (!(1.0f - c >= 0.0f)) c = 1.0f;
    return LyN::CRuntime::libm_sse2_asinf(c);
}

}  // namespace

JointBodies JointBodies::of(const Body& a, const Body& b) {
    JointBodies j;
    j.fa = Frame::from(a.transform());
    j.fb = Frame::from(b.transform());
    j.comA = V4::from(static_cast<const RigidBody&>(a).localCenterOfMass());
    j.bStatic = !b.proxy.movable();
    if (!j.bStatic) j.comB = V4::from(static_cast<const RigidBody&>(b).localCenterOfMass());
    j.ia = a.islandSlot;
    j.ib = b.islandSlot;

    return j;
}

M34 skewRows(V4 r) { return {V4{0, r.z, -r.y, 0}, V4{-r.z, 0, r.x, 0}, V4{r.y, -r.x, 0, 0}}; }

void addAnchorBlock(JointRowContext& c, const JointBodies& j, V4 anchorA, V4 anchorB) {
    const V4 pA = j.fa.apply(anchorA);
    const V4 pB = j.fb.apply(anchorB);
    const V4 negArmA = -arm(j.fa, anchorA - j.comA);
    const V4 bias = withW((pA - pB) * (V4::splat(c.invH) * c.beta), kMax);

    if (j.bStatic) {
        BlockRow& r = c.rows.anchors.emplace_back();
        r.slot = nextSlot(c);
        r.body = j.ia;
        r.other = j.ib;
        r.bias = bias;
        r.ja = skewRows(negArmA);

        return;
    }

    BlockRow2& r = c.rows.anchors2.emplace_back();
    r.slot = nextSlot(c);
    r.jaB = skewRows(arm(j.fb, anchorB - j.comB));
    r.body = j.ia;
    r.other = j.ib;
    r.bias = bias;
    r.jaA = skewRows(negArmA);
}

void addLimitRow(JointRowContext& c, const JointBodies& j, V4 axis, V4 angle, V4 dir, V4 limit) {
    const V4 invH = V4::splat(c.invH);
    const V4 err = limit + angle * dir;
    const V4 x = invH * err;
    const bool inside = 0.0f <= err.x && 0.0f <= err.y && 0.0f <= err.z && 0.0f <= err.w;
    const V4 bias = inside ? x : c.beta * x;

    if (j.bStatic) {
        NormalRow& r = c.rows.limits.emplace_back();
        r.slot = nextSlot(c);
        r.body = j.ia;
        r.other = j.ib;
        r.bias = bias;
        r.jl = V4{0, 0, 0, 0};
        r.ja = axis * dir;

        return;
    }

    NormalRow2& r = c.rows.limits2.emplace_back();
    r.slot = nextSlot(c);
    r.jaB = axis * -dir;
    r.body = j.ia;
    r.other = j.ib;
    r.bias = bias;
    r.jl = V4{0, 0, 0, 0};
    r.jaA = axis * dir;
}

void addMotorRow(JointRowContext& c, const JointBodies& j, u32 mode, V4 axis, V4 target, V4 angle, V4 maxVelocity,
                 V4 maxForce) {
    const V4 h = V4::splat(c.h), invH = V4::splat(c.invH);
    V4 v = target;
    if (mode != 2) v = min4(max4((target - angle) * invH, -maxVelocity), maxVelocity);
    const V4 bias = withW(-v, (maxForce * h).x);
    if (j.bStatic) {
        BoundedRow& r = c.rows.motors.emplace_back();
        r.slot = nextSlot(c);
        r.body = j.ia;
        r.other = j.ib;
        r.jl = V4{0, 0, 0, 0};
        r.ja = axis;
        r.bias = bias;

        return;
    }

    BoundedRow2& r = c.rows.motors2.emplace_back();
    r.jaB = -axis;
    r.slot = nextSlot(c);
    r.body = j.ia;
    r.other = j.ib;
    r.jl = V4{0, 0, 0, 0};
    r.jaA = axis;
    r.bias = bias;
}

void addOrientationMotor(JointRowContext& c, const JointBodies& j, V4 maxVelocity, V4 maxForce, const Matrix3& target,
                         const Matrix3& rel, const M34& rotationA) {
    const V4 h = V4::splat(c.h), invH = V4::splat(c.invH);
    const M34 identity{V4{1, 0, 0, 0}, V4{0, 1, 0, 0}, V4{0, 0, 1, 0}};
    BlockRow* one = nullptr;
    BlockRow2* two = nullptr;

    if (j.bStatic) {
        one = &c.rows.motors3.emplace_back();
    } else {
        two = &c.rows.motors3_2.emplace_back();
        two->jaB = {V4{-1, 0, 0, 0}, V4{0, -1, 0, 0}, V4{0, 0, -1, 0}};  // 0xCB2260
    }

    const u32 slot = nextSlot(c);

    // The rotation still to go: q2 ⊗ conj(q1), q1 the relative rotation's, q2 the target's (its
    // sign turned to q1's side)
    const Quaternion q1 = unitQuaternion(rel);
    Quaternion q2 = unitQuaternion(target);
    const f32 d = ((q2.y * q1.y + q2.x * q1.x) + q2.z * q1.z) + q2.w * q1.w;

    if (0.0f > d) q2 = {-q2.x, -q2.y, -q2.z, -q2.w};
    const f32 x1 = -q1.x, y1 = -q1.y, z1 = -q1.z, w1 = q1.w;
    const f32 px = q2.w * x1 + ((q2.z * y1 - q2.y * z1) + q2.x * w1);
    const f32 py = q2.w * y1 + ((q2.x * z1 - q2.z * x1) + q2.y * w1);
    const f32 pz = q2.w * z1 + ((q2.y * x1 - q2.x * y1) + q2.z * w1);
    const f32 pw = q2.w * w1 - ((q2.y * y1 + q2.x * x1) + q2.z * z1);
    const f32 inv = 1.0f / std::sqrt(((px * px + py * py) + pz * pz) + pw * pw);
    const V4 scale = V4::splat(0.4f) * (V4::splat(-2.0f) * invH);  // 0xCB3800, 0xCB3990
    V4 e = V4{clampedAsin(inv * px), clampedAsin(inv * py), clampedAsin(inv * pz), 0} * scale;
    const V4 len = sqrt4(dot4(e, e));

    if (maxVelocity.x < len.x && maxVelocity.y < len.y && maxVelocity.z < len.z) e = (e / len) * maxVelocity;
    const V4 bias = withW(mulRows(rotationA, e), (maxForce * h).x);
    if (one) {
        one->slot = slot;
        one->ja = identity;
        one->bias = bias;
        one->body = j.ia;
        one->other = j.ib;
    } else {
        two->slot = slot;
        two->jaA = identity;
        two->bias = bias;
        two->body = j.ia;
        two->other = j.ib;
    }
}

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
