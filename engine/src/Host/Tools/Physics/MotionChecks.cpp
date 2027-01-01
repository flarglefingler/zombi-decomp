// The motion library's developer checks (tools only; docs/formats/motion.md 11, docs/deviations.md 15 and T55).
// zd_physics's drop and chain runs step a few of the zombie ragdoll's bodies in the real physics world and print one
// line per library step (motionDrop: two bodies falling; motionChain: the whole ragdoll, limp or powered, with its
// joints measured against their limits). The overlap checks (motionOverlapCheck, motionNonFiniteCheck) run synthetic
// queries against the world and print ok / FAIL a line; motionMprSweep counts the overlaps of random shape pairs
// through MPR, with and without deviation 15's guard. The headers of the three parts are in MotionChecks.h.
//
// Was: motion_drop.cpp, motion_chain.cpp, motion_overlap.cpp.
#include "Tools/Physics/MotionChecks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Math/Matrices.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionBody.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/MotionSetup/MtnEffector.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Motion/PhysicsWorld.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Collision/Narrowphase.h"
#include "MotionLibrary/Collision/Overlaps.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Joints/JointSpherical.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Queries/WorldQuery.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"
#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Solver/Islands.h"

namespace Host::Tools {

namespace {

// The runs of motionDrop and motionChain
// Body::sleepState() of a body that has gone to sleep (the low nibble of its proxy's state)
constexpr int kSleepStateAsleep = 2;

// Library steps in one frame: each is half the frame's dt
constexpr int kStepsPerFrame = 2;

// Frames both runs go on after every body sleeps (the start of their countdown)
constexpr int kFramesAfterAsleep = 2;

// The ragdoll starts 1 m above the drop point (its lowest body, in the chain run)
constexpr f32 kDropHeight = 1.0f;

// The thigh of the drop run starts 1 m beside the hips, along x
constexpr f32 kThighOffsetX = 1.0f;

// The chain run prints every body's place each this many frames
constexpr int kBodyListInterval = 20;

// PhysicsBody::setMoveMode: every body limp (mode 0), the hips held (1), a limb under its motors (2), as motionChain's
// comment in MotionChecks.h has them
constexpr u32 kMoveModeLimp = 0;
constexpr u32 kMoveModeHipsHeld = 1;
constexpr u32 kMoveModeLimbMotors = 2;

// Gear::Mat4 holds its rows four floats apart: the position is m[12..14]
constexpr int kMatrixRowStride = 4;
constexpr int kMatrixTranslationX = 12;
constexpr int kMatrixTranslationY = 13;
constexpr int kMatrixTranslationZ = 14;

// The overlap checks
// The capacity the queries are given when a case isn't about the capacity
constexpr u32 kQueryMaxHits = 16;

// Material::queriesFlags of the test mesh's one material, and a mask that does not contain it
constexpr u32 kTestMaterialFlag = 0x2;
constexpr u32 kOtherMaterialFlag = 0x1;

// The sweep of random shape pairs
// Pairs drawn for each kind of pair
constexpr int kPairsPerKind = 6000;

// Convex hulls drawn, the points of each, and the quickhull tolerance each is built within (ShapeConvex::build: 0.03,
// as 0x881980 makes a hull from a .geo's points)
constexpr size_t kHullCount = 12;
constexpr int kHullPointCount = 10;
constexpr f32 kHullTolerance = 0.03f;

// The second shape of a pair is hull number (pair index * 7 + 3) of the drawn ones, so the pairs mix the hulls
constexpr int kSecondHullStride = 7;
constexpr int kSecondHullOffset = 3;

// The second frame of a pair lies within 3 m of the origin; the first is at the origin (reach 0)
constexpr f32 kSecondFrameReach = 3.0f;

// A random unit quaternion is the draw of four values in [-1, 1] whose squared length is within these bounds
constexpr f32 kQuaternionLengthSquaredMin = 0.05f;
constexpr f32 kQuaternionLengthSquaredMax = 1.0f;

// The repeatable draw (Draw::next): a 64-bit LCG, its seed, multiplier and increment (Knuth's MMIX constants), and the
// 24 bits it takes from the state's top
constexpr u64 kDrawSeed = 0x2545F4914F6CDD1Dull;
constexpr u64 kDrawMultiplier = 6364136223846793005ull;
constexpr u64 kDrawIncrement = 1442695040888963407ull;
constexpr int kDrawShift = 40;
constexpr u64 kDrawMask = 0xFFFFFF;
constexpr f32 kDrawScale = 16777216.0f;  // 2^24

// The contact points the body's active manifolds hold
u32 activeContactPoints(const LyN::MotionLibrary::Body& body) {
    u32 count = 0;
    for (const LyN::MotionLibrary::ContactRecord* record : body.records)
        for (const auto& slot : record->manifolds)
            if (slot.manifold->flags & LyN::MotionLibrary::Manifold::Active) count += slot.manifold->count;

    return count;
}

// One body's columns of a motionDrop line
void printBodyRow(const char* name, const LyN::MotionLibrary::RigidBody& body) {
    const LyN::MotionLibrary::Transform& transform = body.transform();
    std::printf(" | %s z %.6f vz %.6f state %u pts %u", name, transform.t.z, body.linearVelocity.z, body.sleepState(),
                activeContactPoints(body));
    if (Gear::switchGet("ZD_DROP_DEBUG"))
        std::printf(" v (%.4f %.4f) w (%.4f %.4f %.4f) timer %.3f flags %02X thr %.2f %.2f %.2f", body.linearVelocity.x,
                    body.linearVelocity.y, body.angularVelocity.x, body.angularVelocity.y, body.angularVelocity.z,
                    body.sleepTimer, body.flags6E, body.sleepThresholds[0], body.sleepThresholds[1],
                    body.sleepThresholds[2]);
}

}  // namespace

void motionDrop(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects, u32 key,
                Gear::Vec3 drop, int frames, f32 dt) {
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics);
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> modifiers;
    for (const LyN::K3D::SceneMotionObject& object : objects) {
        try {
            modifiers.push_back(
                LyN::Motion::Modifier::level(library, object.mtnKey, object.objectKey, object.transform));
        } catch (const Gear::LoadError& error) {
            LOG_WARN(Gear::Module::Motion, "motion: %08X of %s: %s", object.mtnKey,
                     library.nameOf(object.objectKey).c_str(), error.what());
        }
    }

    // The ragdoll's file twice as a level component at the identity, the hips (0) of the first and
    // the right thigh (1) of the second kept (the others disabled: so their joints stay out of the
    // islands, the two bodies apart), made physical and placed
    std::unique_ptr<LyN::Motion::Modifier> ragdoll = LyN::Motion::Modifier::level(library, key, 0, Gear::Mat4{});
    std::unique_ptr<LyN::Motion::Modifier> secondRagdoll = LyN::Motion::Modifier::level(library, key, 0, Gear::Mat4{});
    LyN::Motion::PhysicsEntity& hipsEntity = *ragdoll->entity();
    LyN::Motion::PhysicsEntity& thighEntity = *secondRagdoll->entity();

    for (size_t i = 0; i < hipsEntity.bodyCount(); i++) {
        if (i != 0) hipsEntity.body(i).setEnabled(false);
        if (i != 1) thighEntity.body(i).setEnabled(false);
    }

    LyN::Motion::PhysicsBody& hips = hipsEntity.body(0);
    LyN::Motion::PhysicsBody& thigh = thighEntity.body(1);
    for (LyN::Motion::PhysicsBody* body : {&hips, &thigh}) body->setKeyframed(false);

    Gear::Mat4 placement;
    placement.m[kMatrixTranslationX] = drop.x;
    placement.m[kMatrixTranslationY] = drop.y;
    placement.m[kMatrixTranslationZ] = drop.z + kDropHeight;
    hips.setMatrix(placement);
    placement.m[kMatrixTranslationX] = drop.x + kThighOffsetX;
    thigh.setMatrix(placement);
    for (LyN::Motion::PhysicsBody* body : {&hips, &thigh}) {
        body->setLinearVelocity({0, 0, 0}, true);
        body->setAngularVelocity({0, 0, 0}, true);
    }

    LyN::MotionLibrary::World& world = physics.world(0).library();
    const auto& hipsRigid = static_cast<const LyN::MotionLibrary::RigidBody&>(hips.library());
    const auto& thighRigid = static_cast<const LyN::MotionLibrary::RigidBody&>(thigh.library());

    std::printf(
        "%zu MOTION components; dropped at (%.3f, %.3f, %.3f) + 1 m: hips (sphere) and thigh (capsule) at x + 1\n",
        modifiers.size(), drop.x, drop.y, drop.z);
    std::printf("hips mass %g, thigh mass %g; steps of %g s\n", hipsRigid.mass(), thighRigid.mass(), dt * 0.5f);

    int quiet = -1;
    for (int frame = 0; frame < frames; frame++) {
        for (int step = 0; step < kStepsPerFrame; step++) {
            world.step(dt * 0.5f);
            std::printf("frame %d.%d", frame, step);
            printBodyRow("hips", hipsRigid);
            printBodyRow("thigh", thighRigid);
            std::printf("\n");
        }

        if (quiet < 0 && hipsRigid.sleepState() == kSleepStateAsleep && thighRigid.sleepState() == kSleepStateAsleep)
            quiet = kFramesAfterAsleep;
        if (quiet >= 0 && quiet-- == 0) break;
    }

    secondRagdoll.reset();
    ragdoll.reset();
    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

namespace {

// A 3x3 in rows (the library's row-vector convention: a direction d turns to d·R)
struct Rotation3 {
    Gear::Vec3 rows[3];
};

Gear::Vec3 sum(Gear::Vec3 a, Gear::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

Gear::Vec3 difference(Gear::Vec3 a, Gear::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Gear::Vec3 crossProduct(Gear::Vec3 a, Gear::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Gear::Vec3 normalised(Gear::Vec3 vector) {
    const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    return {vector.x / length, vector.y / length, vector.z / length};
}

// d·R
Gear::Vec3 turn(Gear::Vec3 direction, const Rotation3& matrix) {
    return {direction.x * matrix.rows[0].x + direction.y * matrix.rows[1].x + direction.z * matrix.rows[2].x,
            direction.x * matrix.rows[0].y + direction.y * matrix.rows[1].y + direction.z * matrix.rows[2].y,
            direction.x * matrix.rows[0].z + direction.y * matrix.rows[1].z + direction.z * matrix.rows[2].z};
}

Rotation3 multiply(const Rotation3& a, const Rotation3& b) {
    return {{turn(a.rows[0], b), turn(a.rows[1], b), turn(a.rows[2], b)}};
}

Rotation3 transpose(const Rotation3& matrix) {
    return {{{matrix.rows[0].x, matrix.rows[1].x, matrix.rows[2].x},
             {matrix.rows[0].y, matrix.rows[1].y, matrix.rows[2].y},
             {matrix.rows[0].z, matrix.rows[1].z, matrix.rows[2].z}}};
}

// A joint's frame on one body: (axis, secondary made orthogonal, their cross product)
Rotation3 jointFrame(Gear::Vec3 axis, Gear::Vec3 secondary) {
    const Gear::Vec3 x = normalised(axis);
    const Gear::Vec3 z = normalised(crossProduct(x, secondary));
    return {{x, crossProduct(z, x), z}};
}

Gear::Mat4 matrixOf(const Rotation3& rotation, Gear::Vec3 translation) {
    Gear::Mat4 matrix;
    for (int i = 0; i < 3; i++) {
        matrix.m[kMatrixRowStride * i] = rotation.rows[i].x;
        matrix.m[kMatrixRowStride * i + 1] = rotation.rows[i].y;
        matrix.m[kMatrixRowStride * i + 2] = rotation.rows[i].z;
    }

    matrix.m[kMatrixTranslationX] = translation.x;
    matrix.m[kMatrixTranslationY] = translation.y;
    matrix.m[kMatrixTranslationZ] = translation.z;
    return matrix;
}

struct Diagnosis {
    f32 gap = 0;      // the widest anchor gap (m)
    f32 overrun = 0;  // the worst limit overrun (rad)
};

LyN::MotionLibrary::V4 worldPoint(const LyN::MotionLibrary::Body& body, LyN::MotionLibrary::V4 local) {
    return LyN::MotionLibrary::Frame::from(body.transform()).apply(local);
}

LyN::MotionLibrary::V4 worldDirection(const LyN::MotionLibrary::Body& body, LyN::MotionLibrary::V4 local) {
    return LyN::MotionLibrary::mulRows(LyN::MotionLibrary::Frame::from(body.transform()).rotation(), local);
}

// Each joint's anchor gap and limits, measured as its setup does (the swing's ellipse error, the
// twist about A's axis, the hinge's angle)
Diagnosis diagnose(LyN::Motion::Modifier& modifier, bool print) {
    Diagnosis diagnosis;
    for (size_t i = 0; i < modifier.constraintCount(); i++) {
        LyN::Motion::Joint* joint = modifier.constraint(i).joint.get();
        if (!joint) continue;

        const LyN::MotionLibrary::Constraint& constraint = joint->library();
        const LyN::MotionLibrary::Body& bodyA = *constraint.bodyA;
        const LyN::MotionLibrary::Body& bodyB = *constraint.bodyB;

        if (constraint.type() == LyN::MotionLibrary::Constraint::kHinge) {
            const auto& hinge = static_cast<const LyN::MotionLibrary::Hinge&>(constraint);
            const LyN::MotionLibrary::V4 gap =
                worldPoint(bodyA, hinge.desc.anchorA) - worldPoint(bodyB, hinge.desc.anchorB);

            diagnosis.gap = std::max(diagnosis.gap, std::sqrt(LyN::MotionLibrary::dot3(gap, gap)));

            const f32 angle = LyN::MotionLibrary::angleAbout(worldDirection(bodyB, hinge.desc.axisB),
                                                             worldDirection(bodyA, hinge.desc.secondaryA),
                                                             worldDirection(bodyB, hinge.desc.secondaryB))
                                  .x;
            const f32 limitOverrun = std::max(angle - hinge.desc.maxLimit, hinge.desc.minLimit - angle);

            diagnosis.overrun = std::max(diagnosis.overrun, limitOverrun);
            if (print)
                std::printf(
                    "  hinge %u -> %u: gap %.5f angle %.4f in [%.3f, %.3f]\n",
                    modifier.file().constraints[i].baseBodyIndex, modifier.file().constraints[i].attachedBodyIndex,
                    std::sqrt(LyN::MotionLibrary::dot3(gap, gap)), angle, hinge.desc.minLimit, hinge.desc.maxLimit);
        } else if (constraint.type() == LyN::MotionLibrary::Constraint::kSpherical) {
            const auto& spherical = static_cast<const LyN::MotionLibrary::Spherical&>(constraint);
            const LyN::MotionLibrary::V4 gap =
                worldPoint(bodyA, spherical.desc.anchorA) - worldPoint(bodyB, spherical.desc.anchorB);

            diagnosis.gap = std::max(diagnosis.gap, std::sqrt(LyN::MotionLibrary::dot3(gap, gap)));

            const LyN::MotionLibrary::V4 axisA = worldDirection(bodyA, spherical.desc.axisA);
            const LyN::MotionLibrary::V4 axisB = worldDirection(bodyB, spherical.desc.axisB);
            const LyN::MotionLibrary::V4 secondaryA = worldDirection(bodyA, spherical.desc.secondaryA);
            const LyN::MotionLibrary::V4 secondaryB = worldDirection(bodyB, spherical.desc.secondaryB);
            LyN::MotionLibrary::V4 swingAxis = LyN::MotionLibrary::cross4(axisA, axisB);

            if (std::sqrt(LyN::MotionLibrary::dot3(swingAxis, swingAxis)) < 1e-4f)
                swingAxis = LyN::MotionLibrary::cross4(axisB, LyN::MotionLibrary::V4{1, 0, 0, 0});
            swingAxis = swingAxis *
                        LyN::MotionLibrary::V4::splat(1.0f / std::sqrt(LyN::MotionLibrary::dot3(swingAxis, swingAxis)));

            const LyN::MotionLibrary::V4 swing = LyN::MotionLibrary::angleAbout(swingAxis, axisA, axisB);
            const LyN::MotionLibrary::V4 phi = LyN::MotionLibrary::angleAbout(axisB, secondaryB, swingAxis);
            const LyN::MotionLibrary::ConeLimit cone =
                LyN::MotionLibrary::coneLimit(-swing, phi, LyN::MotionLibrary::V4::splat(spherical.desc.cone1),
                                              LyN::MotionLibrary::V4::splat(spherical.desc.cone2), swingAxis, axisA);
            const LyN::MotionLibrary::Matrix3 undo = LyN::MotionLibrary::axisAngle(swingAxis.xyz(), swing.x);
            const LyN::MotionLibrary::M34 undoRows{LyN::MotionLibrary::V4::from(undo.row[0]),
                                                   LyN::MotionLibrary::V4::from(undo.row[1]),
                                                   LyN::MotionLibrary::V4::from(undo.row[2])};
            const f32 twist =
                LyN::MotionLibrary::angleAbout(axisA, secondaryA, LyN::MotionLibrary::mulRows(undoRows, secondaryB)).x;

            diagnosis.overrun =
                std::max({diagnosis.overrun, -cone.error.x, std::fabs(twist) - spherical.desc.twistLimit});
            if (print)
                std::printf("  spherical %u -> %u: gap %.5f swing %.4f cone error %.4f (cones %.2f / %.2f) twist %.4f "
                            "(limit %.3f)\n",
                            modifier.file().constraints[i].baseBodyIndex,
                            modifier.file().constraints[i].attachedBodyIndex,
                            std::sqrt(LyN::MotionLibrary::dot3(gap, gap)), -swing.x, cone.error.x, spherical.desc.cone1,
                            spherical.desc.cone2, twist, spherical.desc.twistLimit);
        }
    }

    return diagnosis;
}

}  // namespace

void motionChain(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects, u32 key,
                 Gear::Vec3 drop, int frames, f32 dt, bool powered) {
    LyN::Motion::Physics physics;
    LyN::Motion::Physics* previous = LyN::Motion::Physics::instance();
    LyN::Motion::Physics::setInstance(&physics);
    std::vector<std::unique_ptr<LyN::Motion::Modifier>> modifiers;
    for (const LyN::K3D::SceneMotionObject& object : objects) {
        try {
            modifiers.push_back(
                LyN::Motion::Modifier::level(library, object.mtnKey, object.objectKey, object.transform));
        } catch (const Gear::LoadError& error) {
            LOG_WARN(Gear::Module::Motion, "motion: %08X of %s: %s", object.mtnKey,
                     library.nameOf(object.objectKey).c_str(), error.what());
        }
    }

    std::unique_ptr<LyN::Motion::Modifier> ragdoll = LyN::Motion::Modifier::level(library, key, 0, Gear::Mat4{});
    LyN::Motion::PhysicsEntity& entity = *ragdoll->entity();
    const LyN::Motion::File& file = ragdoll->file();

    // The bind pose from the joints' frames, parents first (the file's order has them so)
    const size_t bodyCount = entity.bodyCount();
    std::vector<Rotation3> rotations(bodyCount, Rotation3{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}});
    std::vector<Gear::Vec3> positions(bodyCount, Gear::Vec3{0, 0, 0});

    for (const LyN::Motion::Constraint& constraint : file.constraints) {
        const u32 baseIndex = constraint.baseBodyIndex;
        const u32 attachedIndex = constraint.attachedBodyIndex;

        // F_a·R_a = F_b·R_b: R_a = F_aᵀ·F_b·R_b; the anchors meet
        const Rotation3 baseFrame = jointFrame(constraint.axisOnBase, constraint.secondaryOnBase);
        const Rotation3 attachedFrame = jointFrame(constraint.axisOnAttached, constraint.secondaryOnAttached);
        rotations[attachedIndex] = multiply(transpose(attachedFrame), multiply(baseFrame, rotations[baseIndex]));
        positions[attachedIndex] =
            difference(sum(positions[baseIndex], turn(constraint.anchorOnBase, rotations[baseIndex])),
                       turn(constraint.anchorOnAttached, rotations[attachedIndex]));
    }

    f32 lowest = positions[0].z;
    for (const Gear::Vec3& position : positions) lowest = std::min(lowest, position.z);

    const Gear::Vec3 lift{drop.x, drop.y, drop.z + kDropHeight - lowest};
    for (size_t i = 0; i < bodyCount; i++) {
        LyN::Motion::PhysicsBody& body = entity.body(i);

        // Limp: every body free; powered: the hips (body 0) held, the limbs under their motors
        u32 moveMode;
        if (powered && i != 0)
            moveMode = kMoveModeLimbMotors;
        else if (powered)
            moveMode = kMoveModeHipsHeld;
        else
            moveMode = kMoveModeLimp;
        body.setMoveMode(moveMode);

        body.setMatrix(matrixOf(rotations[i], sum(positions[i], lift)));
        body.setLinearVelocity({0, 0, 0}, true);
        body.setAngularVelocity({0, 0, 0}, true);
    }

    if (powered) {
        // The motors' targets: the bind pose's relative rotations (a hinge's angle there, a spherical
        // joint's relative rotation as its setup forms it, mulBA(RB⁻¹, RA))
        for (size_t i = 0; i < ragdoll->constraintCount(); i++) {
            LyN::Motion::Joint* joint = ragdoll->constraint(i).joint.get();
            if (!joint) continue;

            const LyN::MotionLibrary::Constraint& constraint = joint->library();
            if (constraint.type() == LyN::MotionLibrary::Constraint::kHinge) {
                const auto& hinge = static_cast<const LyN::MotionLibrary::Hinge&>(constraint);
                joint->setHingeTarget(
                    LyN::MotionLibrary::angleAbout(worldDirection(*constraint.bodyB, hinge.desc.axisB),
                                                   worldDirection(*constraint.bodyA, hinge.desc.secondaryA),
                                                   worldDirection(*constraint.bodyB, hinge.desc.secondaryB))
                        .x);
            } else if (constraint.type() == LyN::MotionLibrary::Constraint::kSpherical) {
                const LyN::MotionLibrary::M34 rotationA =
                    LyN::MotionLibrary::Frame::from(constraint.bodyA->transform()).rotation();
                const LyN::MotionLibrary::M34 rotationB =
                    LyN::MotionLibrary::Frame::from(constraint.bodyB->transform()).rotation();
                const LyN::MotionLibrary::M34 relative =
                    LyN::MotionLibrary::mulBA(LyN::MotionLibrary::inverse3(rotationB), rotationA);
                Gear::Mat4 target;
                const LyN::MotionLibrary::V4 relativeRows[3] = {relative.r0, relative.r1, relative.r2};

                for (int row = 0; row < 3; row++) {
                    target.m[kMatrixRowStride * row] = relativeRows[row].x;
                    target.m[kMatrixRowStride * row + 1] = relativeRows[row].y;
                    target.m[kMatrixRowStride * row + 2] = relativeRows[row].z;
                }

                joint->setSphericalTarget(target);
            }
        }
    }

    LyN::MotionLibrary::World& world = physics.world(0).library();
    std::printf("%zu MOTION components; the ragdoll's %zu bodies and %zu joints, %s, its lowest body 1 m above "
                "(%.3f, %.3f, %.3f)\n",
                modifiers.size(), bodyCount, ragdoll->constraintCount(),
                powered ? "powered (the hips held, the limbs' motors on)" : "limp", drop.x, drop.y, drop.z);
    std::printf("steps of %g s\n", dt * 0.5f);

    int quiet = -1;
    for (int frame = 0; frame < frames; frame++) {
        world.step(dt * 0.5f);
        world.step(dt * 0.5f);

        u32 asleep = 0;
        for (size_t i = 0; i < bodyCount; i++)
            if (entity.body(i).library().sleepState() == kSleepStateAsleep) asleep++;

        const Diagnosis diagnosis = diagnose(*ragdoll, false);
        const LyN::MotionLibrary::Transform& hips = entity.body(0).library().transform();
        std::printf("frame %d | hips z %.6f | asleep %u | gap %.6f | overrun %.6f\n", frame, hips.t.z, asleep,
                    diagnosis.gap, diagnosis.overrun);
        if (frame % kBodyListInterval == 0)
            for (size_t i = 0; i < bodyCount; i++) {
                const LyN::MotionLibrary::Transform& transform = entity.body(i).library().transform();
                std::printf("  body %zu at (%.5f, %.5f, %.5f) state %u\n", i, transform.t.x, transform.t.y,
                            transform.t.z, entity.body(i).library().sleepState());
            }

        if (quiet < 0 && asleep == bodyCount) quiet = kFramesAfterAsleep;
        if (quiet >= 0 && quiet-- == 0) break;
    }

    std::printf("the joints at the end:\n");
    diagnose(*ragdoll, true);
    ragdoll.reset();
    modifiers.clear();
    LyN::Motion::Physics::setInstance(previous);
}

int motionRayExitsCheck() {
    // A sphere (radius 0.5) at the origin and a capsule (radius 0.5, half length 1, axis along y) at x = 6, each in
    // a static body of its own
    LyN::MotionLibrary::World world("ray exits check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body sphereBody(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Body capsuleBody(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    sphereBody.addShape(std::make_unique<LyN::MotionLibrary::ShapeSphere>(0.5f), at);
    at.t = {6, 0, 0};
    capsuleBody.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(1.0f, 0.5f), at);  // (half length, radius)
    entity.addBody(sphereBody);
    entity.addBody(capsuleBody);
    world.addEntity(entity);

    int failures = 0;
    const f32 tolerance = 1e-4f;
    LyN::MotionLibrary::QueryFilter filter;

    // One cast: the hits' distances, in order, and the first's point and normal when given
    auto check = [&](const char* name, Gear::Vec3 origin, Gear::Vec3 direction, f32 length, u32 flags,
                     std::vector<f32> distances, Gear::Vec3 point, Gear::Vec3 normal) {
        filter.flags = flags;
        const LyN::MotionLibrary::QueryResult result =
            LyN::MotionLibrary::castRayWorld(world, origin, direction, length, kQueryMaxHits, filter);
        bool ok = result.hits.size() == distances.size();

        for (size_t i = 0; ok && i < distances.size(); i++)
            ok = std::fabs(result.hits[i].distance - distances[i]) < tolerance;
        if (ok && !result.hits.empty()) {
            const LyN::MotionLibrary::QueryHit& first = result.hits[0];
            const Gear::Vec3 from = first.position;
            const Gear::Vec3 outward = first.normal;

            ok = std::fabs(from.x - point.x) < tolerance && std::fabs(from.y - point.y) < tolerance &&
                 std::fabs(from.z - point.z) < tolerance && std::fabs(outward.x - normal.x) < tolerance &&
                 std::fabs(outward.y - normal.y) < tolerance && std::fabs(outward.z - normal.z) < tolerance;
        }

        std::printf("ray exits %s: %zu hits %s\n", name, result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    constexpr u32 kFlagsNone = 0;
    constexpr u32 kFlagsExits = 0x2;
    const Gear::Vec3 right{1, 0, 0};
    const Gear::Vec3 up{0, 1, 0};

    // The sphere: from its centre the ray has no hit without the flag and the exit with it; from outside, the entry
    // and the exit
    check("sphere from inside, flags 0", {0, 0, 0}, right, 2, kFlagsNone, {}, {}, {});
    check("sphere from inside, flags 2", {0, 0, 0}, right, 2, kFlagsExits, {0.5f}, {0.5f, 0, 0}, {1, 0, 0});
    check("sphere from inside, too short", {0, 0, 0}, right, 0.4f, kFlagsExits, {}, {}, {});
    check("sphere through, flags 2", {-2, 0, 0}, right, 4, kFlagsExits, {1.5f, 2.5f}, {-0.5f, 0, 0}, {-1, 0, 0});
    check("sphere through, flags 0", {-2, 0, 0}, right, 4, kFlagsNone, {1.5f}, {-0.5f, 0, 0}, {-1, 0, 0});

    // The capsule: from its centre across the cylinder, along the axis through the top cap; from outside, both
    // sides of the cylinder
    check("capsule from inside, flags 0", {6, 0, 0}, right, 2, kFlagsNone, {}, {}, {});
    check("capsule across, flags 2", {6, 0, 0}, right, 2, kFlagsExits, {0.5f}, {6.5f, 0, 0}, {1, 0, 0});
    check("capsule up the axis, flags 2", {6, 0, 0}, up, 3, kFlagsExits, {1.5f}, {6, 1.5f, 0}, {0, 1, 0});
    check("capsule through the cylinder, flags 2", {3, 0, 0}, right, 6, kFlagsExits, {2.5f, 3.5f}, {5.5f, 0, 0},
          {-1, 0, 0});
    check("capsule through the cylinder, flags 0", {3, 0, 0}, right, 6, kFlagsNone, {2.5f}, {5.5f, 0, 0}, {-1, 0, 0});
    check("capsule down through both caps, flags 2", {6, 3, 0}, {0, -1, 0}, 6, kFlagsExits, {1.5f, 4.5f}, {6, 1.5f, 0},
          {0, 1, 0});

    // The entity-list cast (the record kind 2): the same hit from the capsule's own body, the sphere's body ignored
    {
        filter.flags = kFlagsExits;
        const std::vector<LyN::MotionLibrary::Body*> list{&capsuleBody};
        const LyN::MotionLibrary::QueryResult result =
            LyN::MotionLibrary::castRayEntityBodies(list, {6, 0, 0}, right, 2, kQueryMaxHits, filter);
        const bool ok = result.hits.size() == 1 && std::fabs(result.hits[0].distance - 0.5f) < tolerance;

        std::printf("ray exits entity bodies: %zu hits %s\n", result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;

        const std::vector<LyN::MotionLibrary::Body*> other{&sphereBody};
        const LyN::MotionLibrary::QueryResult none =
            LyN::MotionLibrary::castRayEntityBodies(other, {6, 0, 0}, right, 2, kQueryMaxHits, filter);
        const bool noneOk = none.hits.empty();

        std::printf("ray exits other entity's bodies: %zu hits %s\n", none.hits.size(), noneOk ? "ok" : "FAIL");
        if (!noneOk) ++failures;
    }

    world.removeEntity(entity);
    entity.removeBody(sphereBody);
    entity.removeBody(capsuleBody);

    return failures ? 1 : 0;
}

int motionOverlapCheck() {
    LyN::MotionLibrary::World world("overlap check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    // A sphere at the origin, a box at x = 3 and a capsule at x = 6, in one static body
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeSphere>(0.5f), at);
    at.t = {3, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeBox>(Gear::Vec3{0.5f, 0.5f, 0.5f}), at);
    at.t = {6, 0, 0};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);

    int failures = 0;
    auto check = [&](const char* name, const LyN::MotionLibrary::QueryResult& result, bool hit, size_t count) {
        const bool ok = result.hit == hit && result.hits.size() == count;
        std::printf("overlap %s: hit %d count %zu %s\n", name, int(result.hit), result.hits.size(), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    LyN::MotionLibrary::QueryFilter filter;
    check("sphere tangent", LyN::MotionLibrary::overlapSphereWorld(world, {1, 0, 0}, 0.5f, kQueryMaxHits, filter), true,
          1);
    check("sphere outside", LyN::MotionLibrary::overlapSphereWorld(world, {1.01f, 0, 0}, 0.5f, kQueryMaxHits, filter),
          false, 0);
    check("box corner outside",
          LyN::MotionLibrary::overlapSphereWorld(world, {3.9f, .9f, 0}, 0.5f, kQueryMaxHits, filter), false, 0);
    check("box face", LyN::MotionLibrary::overlapSphereWorld(world, {3.8f, 0, 0}, 0.5f, kQueryMaxHits, filter), true,
          1);
    check("capsule end", LyN::MotionLibrary::overlapSphereWorld(world, {6, 1.7f, 0}, 0.5f, kQueryMaxHits, filter), true,
          1);
    check("multi shape", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, kQueryMaxHits, filter), true, 3);
    check("limit", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 2, filter), true, 2);
    check("any", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, 0, filter), true, 0);

    filter.any = 0;
    check("mask", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, kQueryMaxHits, filter), false, 0);

    filter.any = ~0ull;
    filter.materialAny = 0;
    check("material", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, kQueryMaxHits, filter), false, 0);

    filter.materialAny = ~0u;
    filter.ignored.push_back(&entity);
    check("ignored", LyN::MotionLibrary::overlapSphereWorld(world, {3, 0, 0}, 4, kQueryMaxHits, filter), false, 0);
    filter.ignored.clear();

    // The box queries (0x881160 -> 0x880AC0, physics::Interface vt+0xB4): the same shapes, the box at
    // `at` with half extents `h` (the engine's queries are axis-aligned)
    auto boxAt = [&](Gear::Vec3 centre, Gear::Vec3 halfExtents, u32 maxHits = kQueryMaxHits) {
        LyN::MotionLibrary::Transform frame;
        frame.t = centre;
        return LyN::MotionLibrary::overlapBoxWorld(world, frame, halfExtents, maxHits, filter);
    };

    check("box on sphere", boxAt({1.2f, 0, 0}, {0.5f, 0.5f, 0.5f}), false, 0);
    check("box touching sphere", boxAt({1.0f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box on box", boxAt({3.9f, 0, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box beside box", boxAt({4.2f, 0, 0}, {0.1f, 0.5f, 0.5f}), false, 0);
    check("box on capsule", boxAt({6, 1.7f, 0}, {0.5f, 0.5f, 0.5f}), true, 1);
    check("box over all three", boxAt({3, 0, 0}, {4, 1, 1}), true, 3);
    check("box limit", boxAt({3, 0, 0}, {4, 1, 1}, 2), true, 2);
    check("box any", boxAt({3, 0, 0}, {4, 1, 1}, 0), true, 0);

    filter.any = 0;
    check("box mask", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);

    filter.any = ~0ull;
    filter.ignored.push_back(&entity);
    check("box ignored", boxAt({3, 0, 0}, {4, 1, 1}), false, 0);
    filter.ignored.clear();

    // Against a given list of bodies (vt+0xB0, 0x8812B0): only that body, whatever else is in the world
    {
        LyN::MotionLibrary::Transform frame;
        frame.t = {3, 0, 0};
        const std::vector<LyN::MotionLibrary::Body*> list{&body};
        check("box on its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), true, 0);

        frame.t = {30, 0, 0};
        check("box off its body", LyN::MotionLibrary::overlapBoxBodies(list, frame, {4, 1, 1}, 0, filter), false, 0);
    }

    // A mesh (the box-mesh pair, 0x908860 -> 0x91EE90): a square of two triangles in the mesh's z = 0
    // plane, the body turned a quarter (the plane at x = 20) and the mesh scaled (2, 2, 1)
    {
        LyN::MotionLibrary::Entity meshEntity("mesh");
        LyN::MotionLibrary::Body meshBody(LyN::MotionLibrary::Body::kStatic);
        std::vector<Gear::Vec3> vertices = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        auto meshData = std::make_shared<LyN::MotionLibrary::MeshData>(vertices, std::vector<u16>{0, 1, 2, 0, 2, 3});
        auto mesh = std::make_unique<LyN::MotionLibrary::ShapeMesh>(meshData);

        mesh->scale = {2, 2, 1};

        LyN::MotionLibrary::Material taggedMaterial;
        taggedMaterial.queriesFlags = kTestMaterialFlag;
        mesh->triangleMaterials = {&taggedMaterial};
        mesh->triangleMaterial = {0, 0};
        meshBody.addShape(std::move(mesh), LyN::MotionLibrary::Transform{});

        LyN::MotionLibrary::Transform turned;
        turned.x = {0, 0, 1};
        turned.y = {0, 1, 0};
        turned.z = {-1, 0, 0};
        turned.t = {20, 0, 0};
        meshBody.setTransform(turned);
        meshEntity.addBody(meshBody);
        world.addEntity(meshEntity);
        check("mesh crossed", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh beside", boxAt({20.3f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh past its edge", boxAt({20.0f, 2.3f, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh at its corner", boxAt({20.0f, 1.9f, 1.9f}, {0.25f, 0.25f, 0.25f}), true, 1);

        // The sphere-mesh pair (0x91CF20, the sphere-then-mesh order's wrapper at 0x908DC9): the same
        // plane, the sphere's centre against the nearest point of a triangle (0x8CB7D0)
        auto sphereAt = [&](Gear::Vec3 centre, f32 radius) {
            return LyN::MotionLibrary::overlapSphereWorld(world, centre, radius, kQueryMaxHits, filter);
        };

        check("mesh sphere crossed", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere beside", sphereAt({20.3f, 0, 0}, 0.25f), false, 0);
        check("mesh sphere behind", sphereAt({19.8f, 0, 0}, 0.25f), true, 1);
        check("mesh sphere past its edge", sphereAt({20.0f, 2.3f, 0}, 0.25f), false, 0);
        check("mesh sphere at its corner", sphereAt({20.0f, 2.1f, 2.1f}, 0.25f), true, 1);
        check("mesh sphere off its corner", sphereAt({20.0f, 2.2f, 2.2f}, 0.25f), false, 0);

        filter.materialAny = kOtherMaterialFlag;
        check("mesh material masked", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), false, 0);
        check("mesh sphere material masked", sphereAt({20.2f, 0, 0}, 0.25f), false, 0);

        filter.materialAny = kTestMaterialFlag;
        filter.materialAll = kTestMaterialFlag;
        check("mesh material kept", boxAt({20.2f, 0, 0}, {0.25f, 0.25f, 0.25f}), true, 1);
        check("mesh sphere material kept", sphereAt({20.2f, 0, 0}, 0.25f), true, 1);

        filter.materialAny = ~0u;
        filter.materialAll = 0;
        world.removeEntity(meshEntity);
        meshEntity.removeBody(meshBody);
    }

    world.removeEntity(entity);
    entity.removeBody(body);
    return failures ? 1 : 0;
}

// The freeze of the maintainer's live play (a burning zombie's ragdoll body whose box is centred at (-311.32, 113.96, NaN), the
// query of PhysicsBody::ignoreOverlappedBodies): the world has capsules, one at that place and one at the origin, and a box
// query is made at a centre with a NaN or infinite lane. MPR's loops (box-capsule, 0x91ACF0) never end on it in the exe
// (every one of its tests is a CMPLEPS / CMPLTPS, false on a NaN, and it has no counter); with deviation 15's guard it
// ends with no overlap, and a finite query at the same places still hits. The non-finite queries ask the bodies' list
// (physics::Interface vt+0xB0, mode 2 of 0x8D8250: no tree walk): the world's walk of the exe's k-d tree prunes a node
// by tests false on a NaN (0x9103E0), and a one-node tree like this world's gives it nothing to walk, so only a proxy in
// an ancestor or a path node of a deeper tree can reach MPR through it
int motionNonFiniteCheck() {
    LyN::MotionLibrary::World world("non-finite check");
    LyN::MotionLibrary::Entity entity("shapes");
    LyN::MotionLibrary::Body body(LyN::MotionLibrary::Body::kStatic);
    LyN::MotionLibrary::Transform at;

    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    at.t = {-311.32f, 113.96f, 6.0f};
    body.addShape(std::make_unique<LyN::MotionLibrary::ShapeCapsule>(0.5f, 1.0f), at);
    entity.addBody(body);
    world.addEntity(entity);

    int failures = 0;
    LyN::MotionLibrary::QueryFilter filter;
    auto query = [&](const char* name, Gear::Vec3 centre, Gear::Vec3 half, bool hit, bool inList = false) {
        LyN::MotionLibrary::Transform frame;
        frame.t = centre;
        std::printf("non-finite query %s: ", name);
        std::fflush(stdout);

        const LyN::MotionLibrary::QueryResult result =
            inList
                ? LyN::MotionLibrary::overlapBoxBodies(world.broadPhase().proxies(), frame, half, kQueryMaxHits, filter)
                : LyN::MotionLibrary::overlapBoxWorld(world, frame, half, kQueryMaxHits, filter);
        const bool ok = result.hit == hit;

        std::printf("hit %d %s\n", int(result.hit), ok ? "ok" : "FAIL");
        if (!ok) ++failures;
    };

    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    const f32 inf = std::numeric_limits<f32>::infinity();
    const Gear::Vec3 half{0.5f, 0.5f, 0.5f};

    query("finite box on the capsule", {0, 0.4f, 0}, half, true);
    query("finite box on the far capsule", {-311.32f, 113.96f, 6.2f}, half, true);
    query("centre z NaN (the freeze's)", {-311.32f, 113.96f, nan}, half, false, true);
    query("centre z NaN at the capsule", {0, 0, nan}, half, false, true);
    query("centre x NaN at the capsule", {nan, 0, 0}, half, false, true);
    query("centre y infinite at the capsule", {0, inf, 0}, half, false, true);
    query("half extent NaN by the capsule", {0, 0.4f, 0}, {nan, 0.5f, 0.5f}, false, true);
    query("finite box on the capsule again", {0, 0.4f, 0}, half, true);
    world.removeEntity(entity);
    entity.removeBody(body);

    return failures ? 1 : 0;
}

namespace {

// A repeatable draw (a 64-bit LCG), uniform in [lo, hi)
struct Draw {
    u64 state = kDrawSeed;

    f32 next(f32 lo, f32 hi) {
        state = state * kDrawMultiplier + kDrawIncrement;
        return lo + f32((state >> kDrawShift) & kDrawMask) / kDrawScale * (hi - lo);
    }
};

// A random frame: the rotation of a unit quaternion drawn from four values, the translation within `reach`
LyN::MotionLibrary::Transform randomFrame(Draw& draw, f32 reach) {
    f32 quaternion[4];
    f32 lengthSquared = 0;
    do {
        lengthSquared = 0;
        for (f32& component : quaternion) {
            component = draw.next(-1.0f, 1.0f);
            lengthSquared += component * component;
        }
    } while (lengthSquared < kQuaternionLengthSquaredMin || lengthSquared > kQuaternionLengthSquaredMax);

    const f32 inverseLength = 1.0f / std::sqrt(lengthSquared);
    const f32 w = quaternion[0] * inverseLength;
    const f32 x = quaternion[1] * inverseLength;
    const f32 y = quaternion[2] * inverseLength;
    const f32 z = quaternion[3] * inverseLength;

    LyN::MotionLibrary::Transform frame;
    frame.x = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    frame.y = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    frame.z = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    frame.t = {draw.next(-reach, reach), draw.next(-reach, reach), draw.next(-reach, reach)};

    return frame;
}

std::unique_ptr<LyN::MotionLibrary::ShapeConvex> randomHull(Draw& draw) {
    std::vector<Gear::Vec3> points;
    for (int i = 0; i < kHullPointCount; i++)
        points.push_back({draw.next(-1.5f, 1.5f), draw.next(-1.0f, 1.0f), draw.next(-2.0f, 2.0f)});

    return LyN::MotionLibrary::ShapeConvex::build(points.data(), u32(points.size()), kHullTolerance);
}

}  // namespace

int motionMprSweep() {
    Draw draw;
    std::vector<std::unique_ptr<LyN::MotionLibrary::ShapeConvex>> hulls;
    while (hulls.size() < kHullCount)
        if (auto hull = randomHull(draw)) hulls.push_back(std::move(hull));

    LyN::MotionLibrary::ShapeBox box({0.6f, 0.4f, 1.1f});
    LyN::MotionLibrary::ShapeCapsule capsule(0.5f, 0.9f);
    LyN::MotionLibrary::ShapeSphere sphere(0.7f);

    // Which shape each side of a pair kind is: the box, the capsule, the sphere or a hull (the draw's index)
    enum ShapeKind { kBox, kCapsule, kSphere, kHull };

    struct Kind {
        const char* name;
        int shapeA;
        int shapeB;
    };

    const Kind kinds[] = {{"box-capsule", kBox, kCapsule},
                          {"box-hull", kBox, kHull},
                          {"capsule-hull", kCapsule, kHull},
                          {"sphere-hull", kSphere, kHull},
                          {"hull-hull", kHull, kHull}};

    auto shapeOf = [&](int which, int i) -> const LyN::MotionLibrary::Shape* {
        switch (which) {
            case kBox:
                return &box;
            case kCapsule:
                return &capsule;
            case kSphere:
                return &sphere;
            default:
                return hulls[size_t(i) % hulls.size()].get();
        }
    };

    for (const Kind& kind : kinds) {
        int hits = 0;
        for (int i = 0; i < kPairsPerKind; i++) {
            const LyN::MotionLibrary::Transform firstFrame = randomFrame(draw, 0.0f);
            const LyN::MotionLibrary::Transform secondFrame = randomFrame(draw, kSecondFrameReach);
            LyN::MotionLibrary::CollisionPair pair{LyN::MotionLibrary::Frame::from(firstFrame),
                                                   LyN::MotionLibrary::Frame::from(secondFrame),
                                                   shapeOf(kind.shapeA, i),
                                                   shapeOf(kind.shapeB, i * kSecondHullStride + kSecondHullOffset),
                                                   false,
                                                   false};

            if (LyN::MotionLibrary::overlapShapes(pair)) ++hits;
        }

        std::printf("mpr sweep %s: %d pairs, %d overlaps\n", kind.name, kPairsPerKind, hits);
    }

    return 0;
}

}  // namespace Host::Tools
