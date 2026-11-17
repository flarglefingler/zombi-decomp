#pragma once

#include "MotionLibrary/Math.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Solver/solver_rows.h"

// The rows the joints' setups share (docs/formats/motion_library.md 5.2, 5.4): the anchor's 3D block
// (0x936030's, 0x9363C0's first part), a limit (0x954C20), a bounded motor (0x955D40) and the
// orientation motor (0x9557D0). Each row takes the next λ slot when it's made.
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
    static JointBodies of(const Body& a, const Body& b);
};

// 0x9355A0: the rows (0, r.z, −r.y), (−r.z, 0, r.x), (r.y, −r.x, 0) (M·v = v × r)
M34 skewRows(V4 r);

// The anchor's block: the anchors' world points ((r0·x + t) + r1·y) + r2·z, their gap
// (pA − pB)·(invH·β) the bias (w: FLT_MAX), the arms' skews: A's of −rA (+0x20), B's of rB
// (+0x80, a moving B); a 0x80-byte row (type 10) or a 0xB0-byte one (11)
void addAnchorBlock(JointRowContext& c, const JointBodies& j, V4 anchorA, V4 anchorB);

// 0x954C20: a limit about `axis`: error = limit + angle·dir; the bias error/h when error ≥ 0 in
// every lane, else β·error/h; Jl = 0, JaA = axis·dir (JaB = axis·−dir); type 8 or 9
void addLimitRow(JointRowContext& c, const JointBodies& j, V4 axis, V4 angle, V4 dir, V4 limit);

// 0x955D40: a hinge's motor about `axis`: the target velocity `target` itself in mode 2, else
// clamp((target − angle)/h, ±maxVelocity); the bias −v, its bound maxForce·h; type 14 or 15
void addMotorRow(JointRowContext& c, const JointBodies& j, u32 mode, V4 axis, V4 target, V4 angle, V4 maxVelocity,
                 V4 maxForce);

// 0x9557D0: a spherical joint's orientation motor: the rotation from `rel` to `target` as a
// quaternion, asin of its vector part × −0.8/h (its length at most maxVelocity) turned by A's
// rotation, the bias; its bound maxForce·h; Ja = I (B's −I); type 12 or 13, which the solver runs
// through the anchor's routines, whose linear part is I too (docs/known-bugs.md #75)
void addOrientationMotor(JointRowContext& c, const JointBodies& j, V4 maxVelocity, V4 maxForce, const Matrix3& target,
                         const Matrix3& rel, const M34& rotationA);

}  // namespace LyN::MotionLibrary
