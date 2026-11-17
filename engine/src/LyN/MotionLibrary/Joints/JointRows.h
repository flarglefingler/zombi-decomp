#pragma once

#include "MotionLibrary/Math.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Solver/solver_rows.h"
#include "MotionLibrary/Joints/Constraint.h"

// JointRows (header): the solver rows the joints' setups share, and the CCD constraint.
//   - JointRowContext: the solve's state and constants a joint's setupRows works with.
//   - JointBodies: a joint's two bodies as its setup reads them.
//   - skewRows, addAnchorBlock, addLimitRow, addMotorRow, addOrientationMotor: the rows the joints make (the anchor's
//     3D block, a limit, a bounded motor, the orientation motor).
//   - CcdConstraint: the one-step distance limit the CCD pass makes (library id 6).
// Was: joint_rows.h (JointRowContext, JointBodies and the row functions), joint_ccd.h (CcdConstraint).
// Specified in docs/formats/motion_library.md 5.2, 5.4 and 7.

namespace LyN::MotionLibrary {

class Body;

// The solve's constants for the joints: 1/h, h, and the joints' factor (0.4 in the velocity pass:
// the solver's flags (S+0x34 & 0x18000000) == 0x8000000; 0 otherwise)
struct JointRowContext {
    SolverState& s;
    SolverRows& rows;
    f32 invH = 0;
    f32 h = 0;
    V4 beta;
    f32 allowedPenetration = 0;  // S+0x1C (the description's +0x18), which the CCD rows' bias reads
};

// A joint's two bodies as its setup reads them: their packed frames (rows and translation, w
// masked), local centres of mass, indices in the island, and whether B doesn't move
struct JointBodies {
    Frame fa, fb;
    V4 comA, comB;
    u16 ia = 0, ib = 0;
    bool bStatic = false;
    static JointBodies of(const Body& bodyA, const Body& bodyB);
};

// The rows the joints' setups share (docs/formats/motion_library.md 5.2, 5.4): the anchor's 3D block
// (0x936030's, 0x9363C0's first part), a limit (0x954C20), a bounded motor (0x955D40) and the
// orientation motor (0x9557D0). Each row takes the next λ slot when it's made.

// 0x9355A0: the rows (0, r.z, −r.y), (−r.z, 0, r.x), (r.y, −r.x, 0) (M·v = v × r; r is `offset`)
M34 skewRows(V4 offset);

// The anchor's block: the anchors' world points ((r0·x + t) + r1·y) + r2·z, their gap
// (pA − pB)·(invH·β) the bias (w: FLT_MAX), the arms' skews: A's of −rA (+0x20), B's of rB
// (+0x80, a moving B); a 0x80-byte row (type 10) or a 0xB0-byte one (11)
void addAnchorBlock(JointRowContext& context, const JointBodies& bodies, V4 anchorA, V4 anchorB);

// 0x954C20: a limit about `axis`: error = limit + angle·dir; the bias error/h when error ≥ 0 in
// every lane, else β·error/h; Jl = 0, JaA = axis·dir (JaB = axis·−dir); type 8 or 9
void addLimitRow(JointRowContext& context, const JointBodies& bodies, V4 axis, V4 angle, V4 direction, V4 limit);

// 0x955D40: a hinge's motor about `axis`: the target velocity `target` itself in mode 2, else
// clamp((target − angle)/h, ±maxVelocity); the bias −v, its bound maxForce·h; type 14 or 15
void addMotorRow(JointRowContext& context, const JointBodies& bodies, u32 mode, V4 axis, V4 target, V4 angle,
                 V4 maxVelocity, V4 maxForce);

// 0x9557D0: a spherical joint's orientation motor: the rotation from `rel` to `target` as a
// quaternion, asin of its vector part × −0.8/h (its length at most maxVelocity) turned by A's
// rotation, the bias; its bound maxForce·h; Ja = I (B's −I); type 12 or 13, which the solver runs
// through the anchor's routines, whose linear part is I too (docs/known-bugs.md #75)
void addOrientationMotor(JointRowContext& context, const JointBodies& bodies, V4 maxVelocity, V4 maxForce,
                         const Matrix3& target, const Matrix3& relative, const M34& rotationA);

// The library's CCD constraint (library kind 6: 0x918AD0, vtable 0xCB3580, 0x80 bytes;
// docs/formats/motion_library.md 7): a one-sided distance limit between a fast small body and a
// shape its cast met, made for one step by the CCD pass (MotionLibrary/Queries/Sweeps.h) and freed after the
// solve. It holds the two contact points in their bodies' frames (+0x50 on A, +0x60 on B) and the
// normal from A to B (+0x70); its rows are a type 2 (B static) or type 3 normal row (0x937120)
// whose bias lets the bodies close the gap and an allowed penetration in one step, with no
// restitution and no friction.
struct CcdConstraint final : Constraint {
    // 0x918AD0(0, body, hit, &P, &N, &d): `body` the cast shape's body, `hit` the body it met, `point`
    // the point on the hit body's shape, `normal` the normal from the hit body's shape to the cast
    // shape's and `separation` the distance along it (the cast shape's own point is P + N·d). The
    // bodies are put in a pair's order (0x8777A0); when `body` comes first the normal is turned.
    CcdConstraint(Body& body, Body& hit, Vec3 point, Vec3 contactNormal, f32 separation);

    Type type() const override { return Constraint::kCcd; }
    void setupRows(JointRowContext& context) override;  // 0x937120

    V4 pointA, pointB;  // +0x50, +0x60: in the bodies' frames, w cleared
    V4 normal;          // +0x70: from A to B
};

}  // namespace LyN::MotionLibrary
