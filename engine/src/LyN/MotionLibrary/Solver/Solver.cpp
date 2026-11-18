#include "MotionLibrary/Solver/Solver.h"

#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "CRuntime/Msvcr110.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/Constraint.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Joints/JointRows.h"
#include "MotionLibrary/Solver/Islands.h"
#include "MotionLibrary/RigidBody.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// The physics library's constraint solver, in four parts, in this order:
//   - solveIsland: one island's solve for a step (the bodies' velocities, the contact and joint rows, the prepare and
//     the velocity iterations, the impulses kept, the velocities written back, the island's sleep test).
//   - The contact setup (setupContactPoints, setupContactPatch and their two-body forms): the rows of a manifold, from
//     the two bodies' frames, velocities and materials.
//   - The prepare and solve routines of the contact rows (normal, friction, patch) and the 1D rows they share.
//   - The prepare and solve routines of the joints' rows (3D blocks, bounded motors, the hinge's 5-DOF block).
// The rows are solved with the exe's packed arithmetic (SSE, four lanes): the order of every float operation is the
// exe's, so an expression keeps its shape. h is the step's time, invH its inverse, λ (`lambda`) a row's impulse.
// Was: solver.cpp, solver_contacts.cpp, solver_rows.cpp.
// Specified in docs/formats/motion_library.md 4 (4.1 to 4.4) and 5.2.

namespace LyN::MotionLibrary {

namespace {

// 0x90D4C0: the friction model's two low bits (the solver's flag word S+0x34 holds the description's +0x24 in bits 0
// and 1, 0x90A3F0); model 0 gives a manifold of more than one point one patch row, else two friction rows per point
constexpr u32 kFrictionModelMask = 3;

// 0x90D470: the joints' factor of the velocity pass (S+0x34: 0x8000000 set, 0x10000000 clear), the β of the joint rows
constexpr f32 kJointFactor = 0.4f;

// The shape type's low 15 bits: bit 15 marks a volumetric shape, the rest is the type (as for the narrowphase's table)
constexpr i32 kShapeTypeMask = 0x7FFF;

// A manifold point's key (the narrowphase's contact key) holds the triangle's index of a mesh contact in its high 16
// bits
constexpr u32 kKeyTriangleShift = 16;

// 0x90C6D0 / 0x90BD90: a sliding direction whose squared length is under this (1e−3 squared, as a float) is replaced
// by any perpendicular of the normal
constexpr f32 kMinimumSlideLengthSquared = 9.9999997e-07f;

// The sum of the patch points' distances from their centroid is taken as at least this (before the division by the
// count: the mean distance)
constexpr f32 kMinimumPatchSpread = 0.001f;

// The patch's sliding direction is replaced when all three of its components are under this
constexpr f32 kSmallSlideComponent = 0.001f;

// 0x90D210: per body M = Rᵀ·Iinv·R (0x90A980, then 0x88C560; zero for a keyframed body) and the
// inverse mass (0 keyframed); V = (v, ω), for a body that isn't keyframed with gravity·h added
// (none when it ignores gravity) and the damping factors powf(1 − d, h) applied
void initBodies(const Island& island, f32 timeStep, V4 gravity, SolverState& state) {
    const size_t bodyCount = island.bodies.size();
    state.invInertia.resize(bodyCount);
    state.invMass.resize(bodyCount);
    state.linear.resize(bodyCount);
    state.angular.resize(bodyCount);

    for (size_t i = 0; i < bodyCount; i++) {
        const auto& body = static_cast<const RigidBody&>(*island.bodies[i]);
        const bool keyframed = body.keyframed();
        const Matrix3 zero{};
        const Matrix3& localInverseInertia = keyframed ? zero : body.inverseInertia();
        const M34 inverseInertiaRows{V4::from(localInverseInertia.row[0]), V4::from(localInverseInertia.row[1]),
                                     V4::from(localInverseInertia.row[2])};
        const Transform& transform = body.transform();
        const M34 rotation{V4::from(transform.x), V4::from(transform.y), V4::from(transform.z)};

        // 0x90A980: row_i = (Iinv.r1·R[1][i] + Iinv.r0·R[0][i]) + Iinv.r2·R[2][i] (Rᵀ·Iinv)
        const M34 rotationTransposed = transpose(rotation);
        const M34 transposedProduct = {mulRows(inverseInertiaRows, rotationTransposed.r0),
                                       mulRows(inverseInertiaRows, rotationTransposed.r1),
                                       mulRows(inverseInertiaRows, rotationTransposed.r2)};

        state.invInertia[i] = mulBA(rotation, transposedProduct);

        V4 linearVelocity = V4::from(body.linearVelocity);
        V4 angularVelocity = V4::from(body.angularVelocity);
        if (!keyframed) {
            const V4 bodyGravity = body.gravityDisabled() ? V4{0, 0, 0, 0} : gravity;
            const V4 velocityWithGravity = bodyGravity * V4::splat(timeStep) + linearVelocity;
            V4 damping = V4::splat(1.0f);

            if (timeStep != 0.0f) {
                const f32 dampingRates[4] = {body.linearDamping[0], body.linearDamping[1], body.linearDamping[2],
                                             body.angularDamping};
                damping = {LyN::CRuntime::libm_sse2_powf(1.0f - dampingRates[0], timeStep),
                           LyN::CRuntime::libm_sse2_powf(1.0f - dampingRates[1], timeStep),
                           LyN::CRuntime::libm_sse2_powf(1.0f - dampingRates[2], timeStep),
                           LyN::CRuntime::libm_sse2_powf(1.0f - dampingRates[3], timeStep)};
            }

            linearVelocity = damping * velocityWithGravity;
            angularVelocity = damping.wwww() * angularVelocity;
        }

        state.linear[i] = linearVelocity;
        state.angular[i] = angularVelocity;
        state.invMass[i] = V4::splat(keyframed ? 0.0f : body.inverseMass());
    }
}

}  // namespace

void solveIsland(Island& island, f32 timeStep, const WorldDesc& desc) {
    SolverState state;
    SolverRows rows;
    ContactConstants constants;

    constants.invH = 1.0f / timeStep;
    constants.baumgarte = desc.contactBaumgarte;
    constants.allowedPenetration = desc.allowedPenetration;
    constants.restitutionCut = desc.restitutionCut;
    initBodies(island, timeStep, V4::from(desc.gravity), state);

    // 0x90D4C0: the contact rows, record by record, manifold by manifold
    for (ContactRecord* record : island.pairs) {
        if (!(record->flags & ContactRecord::AnyActive)) continue;
        const bool twoBodies = record->bodyB->proxy.movable();
        for (ContactRecord::Slot& slot : record->manifolds) {
            Manifold& manifold = *slot.manifold;
            if (!(manifold.flags & Manifold::Active)) continue;
            const bool patch = (desc.frictionModel & kFrictionModelMask) == 0 && 1 < manifold.count;
            if (twoBodies)
                patch ? setupContactPatch2(manifold, constants, state, rows)
                      : setupContactPoints2(manifold, constants, state, rows);
            else
                patch ? setupContactPatch(manifold, constants, state, rows)
                      : setupContactPoints(manifold, constants, state, rows);
        }
    }

    // 0x90D470: the joints' rows (0x909E40 by kind), the solver's flags now the velocity pass's
    // (S+0x34: 0x8000000 set, 0x10000000 clear: the joints' factor 0.4), for each joint whose
    // bodies are enabled. [I] Over a copy of the list: a motor's wake (event 2) could move a body
    // (docs/deviations.md T55 (5))
    JointRowContext jointContext{
        state, rows, constants.invH, timeStep, V4::splat(kJointFactor), constants.allowedPenetration};
    const std::vector<Constraint*> joints = island.constraints;
    for (Constraint* joint : joints) {
        if (!joint->bodyA->enabled() || (joint->bodyB && !joint->bodyB->enabled())) continue;
        joint->setupRows(jointContext);
    }

    // 0x932C60 once, then 0x9331E0 per velocity iteration, type by type: the motors' 3D blocks
    // (13, 12), the limits (9, 8), the anchors (11, 10), the bounded motors (15, 14), the hinges
    // (23, 22), the CCD contacts' rows (3, 2: a normal row's prepare and solve, 0x933760 / 0x951A60,
    // 0x933C20 / 0x934050), the contacts' normals (1, 0), patches (5, 4) and frictions (7, 6). Types
    // 16–21 (6-DOF) and 24 (callbacks) have no rows here
    auto eachRow = [&](auto&& visit) {
        for (BlockRow2& row : rows.motors3_2) visit(row);
        for (BlockRow& row : rows.motors3) visit(row);
        for (NormalRow2& row : rows.limits2) visit(row);
        for (NormalRow& row : rows.limits) visit(row);
        for (BlockRow2& row : rows.anchors2) visit(row);
        for (BlockRow& row : rows.anchors) visit(row);
        for (BoundedRow2& row : rows.motors2) visit(row);
        for (BoundedRow& row : rows.motors) visit(row);
        for (HingeRow2& row : rows.hinges2) visit(row);
        for (HingeRow& row : rows.hinges) visit(row);
        for (NormalRow2& row : rows.ccd2) visit(row);
        for (NormalRow& row : rows.ccd) visit(row);
        for (NormalRow2& row : rows.normals2) visit(row);
        for (NormalRow& row : rows.normals) visit(row);
        for (PatchRow2& row : rows.patches2) visit(row);
        for (PatchRow& row : rows.patches) visit(row);
        for (FrictionRow2& row : rows.frictions2) visit(row);
        for (FrictionRow& row : rows.frictions) visit(row);
    };

    eachRow([&](auto& row) { prepareRow(row, state); });
    for (u32 iteration = 0; iteration < desc.velocityIterations; iteration++)
        eachRow([&](auto& row) { solveRow(row, state); });

    // 0x90D170: each point's normal impulse kept (0 without the warm start)
    for (ContactRecord* record : island.pairs) {
        if (!(record->flags & ContactRecord::AnyActive)) continue;
        for (ContactRecord::Slot& slot : record->manifolds) {
            Manifold& manifold = *slot.manifold;
            if (!(manifold.flags & Manifold::Active)) continue;
            for (u32 i = 0; i < manifold.count; i++) {
                ManifoldPoint& point = manifold.points[i];
                point.impulse = desc.warmStart ? state.lambda[point.rowSlot].x : 0.0f;
            }
        }
    }

    // 0x90D0E0
    for (size_t i = 0; i < island.bodies.size(); i++) {
        auto& body = static_cast<RigidBody&>(*island.bodies[i]);
        body.linearVelocity = state.linear[i].xyz();
        body.angularVelocity = state.angular[i].xyz();
    }

    // The position pass (desc +0x2A iterations: 0 in both worlds, motion_library.md 2.2) is off
    island.finish(timeStep, desc.deactivation, desc.sleepDuration, desc.sleepLinearVelocity, desc.sleepAngularVelocity);
}

namespace {

// The body at its centre of mass (0x90A210): its rotation's rows and ((Y·cy + X·cx) + Z·cz) + T
struct MassFrame {
    M34 rotation;
    V4 centre;
};

MassFrame massFrame(const RigidBody& body) {
    const Transform& transform = body.transform();
    const V4 localCentre = V4::from(body.localCenterOfMass());
    const V4 axisX = V4::from(transform.x);
    const V4 axisY = V4::from(transform.y);
    const V4 axisZ = V4::from(transform.z);

    return {{axisX, axisY, axisZ},
            ((axisY * localCentre.yyyy() + axisX * localCentre.xxxx()) + axisZ * localCentre.zzzz()) +
                V4::from(transform.t)};
}

// The arm of a point in the body: (r0·d.x + r1·d.y) + r2·d.z (r0, r1, r2 the rotation's rows, d the offset)
V4 arm(const M34& rotation, V4 offset) {
    return (rotation.r0 * offset.xxxx() + rotation.r1 * offset.yyyy()) + rotation.r2 * offset.zzzz();
}

// B's point in the world: T + ((r1·p.y + r0·p.x) + r2·p.z)
V4 worldPoint(const Frame& frame, V4 point) { return frame.t + mulRows(frame.rotation(), point); }

// [I] A null material (a .gml id not found: the exe would read through it) is the default one
const Material& materialOf(const Body& body, u16 entry, u32 key) {
    const Shape& shape = *body.entries()[entry].shape;
    const Material* material = shape.material;
    if ((shape.type() & kShapeTypeMask) == Shape::kTriMesh) {
        const auto& mesh = static_cast<const ShapeMesh&>(shape);
        if (!mesh.triangleMaterial.empty()) {
            const u32 triangle = key >> kKeyTriangleShift;
            const u8 materialIndex = triangle < mesh.triangleMaterial.size() ? mesh.triangleMaterial[triangle] : 0;
            material = materialIndex < mesh.triangleMaterials.size() ? mesh.triangleMaterials[materialIndex] : nullptr;
        }
    }

    return material ? *material : Material::defaultMaterial();
}

// The patch's sliding direction is too short to use when its three components are all under kSmallSlideComponent
bool isSmallSlide(V4 slide) {
    const V4 magnitude = abs4(slide);

    return magnitude.x < kSmallSlideComponent && magnitude.y < kSmallSlideComponent &&
           magnitude.z < kSmallSlideComponent;
}

// What the setup of a manifold with one static body B takes from the pair: A's mass frame, local centre of mass and
// velocities, B's frame, the bodies' indices in the island, and the contact constants as vectors
struct PairData {
    const RigidBody* bodyA;
    MassFrame massFrameA;
    V4 localCentreA;
    V4 linearVelocity;  // A's velocities
    V4 angularVelocity;
    Frame frameB;
    u16 islandSlotA;
    u16 islandSlotB;
    V4 friction;               // √(μA·μB), splat
    f32 restitution;           // the larger of the two materials'
    V4 negativeBaumgarteRate;  // −(β·invH), splat
    V4 allowedPenetration;     // splat
    V4 restitutionCut;         // splat
};

PairData pairData(const Manifold& manifold, const ContactConstants& constants) {
    const ContactRecord& record = *manifold.record;
    const auto& bodyA = static_cast<const RigidBody&>(*record.bodyA);
    const Body& bodyB = *record.bodyB;
    PairData pair;

    pair.bodyA = &bodyA;
    pair.massFrameA = massFrame(bodyA);
    pair.localCentreA = V4::from(bodyA.localCenterOfMass());
    pair.linearVelocity = V4::from(bodyA.linearVelocity);
    pair.angularVelocity = V4::from(bodyA.angularVelocity);
    pair.frameB = Frame::from(bodyB.transform());
    pair.islandSlotA = bodyA.islandSlot;
    pair.islandSlotB = bodyB.islandSlot;
    const ManifoldPoint& firstPoint = manifold.points[0];
    const Material& materialA = materialOf(bodyA, firstPoint.shapeA, firstPoint.key);
    const Material& materialB = materialOf(bodyB, firstPoint.shapeB, firstPoint.key);

    pair.friction = V4::splat(std::sqrt(materialA.friction * materialB.friction));
    pair.restitution =
        materialB.restitution - materialA.restitution >= 0.0f ? materialB.restitution : materialA.restitution;
    pair.negativeBaumgarteRate = V4::splat(-(constants.baumgarte * constants.invH));
    pair.allowedPenetration = V4::splat(constants.allowedPenetration);
    pair.restitutionCut = V4::splat(constants.restitutionCut);

    return pair;
}

// The normal row's bias: the Baumgarte term (depth + allowed penetration)·(−β/h), or the
// restitution's vn·e (only below the cut) when that one is the larger in magnitude
template <typename Pair>
V4 normalBias(const Pair& pair, V4 delta, V4 normal, V4 normalVelocity) {
    const V4 depth = dot4(delta, -normal);
    const V4 baumgarteTerm = (depth + pair.allowedPenetration) * pair.negativeBaumgarteRate;
    const V4 restitutionTerm = selectLess(normalVelocity - pair.restitutionCut, V4::splat(0.0f),
                                          normalVelocity * V4::splat(pair.restitution), V4::splat(0.0f));

    return selectLess(abs4(baumgarteTerm) - abs4(restitutionTerm), V4::splat(0.0f), restitutionTerm, baumgarteTerm);
}

// Both bodies of a two-body manifold (0x90BD90 / 0x90AA60's head): their mass frames, local
// centres of mass and velocities (w masked), the pair's friction and restitution
struct PairData2 {
    MassFrame massFrameA;
    MassFrame massFrameB;
    V4 localCentreA;
    V4 localCentreB;
    V4 linearVelocityA;
    V4 angularVelocityA;
    V4 linearVelocityB;
    V4 angularVelocityB;
    u16 islandSlotA;
    u16 islandSlotB;
    V4 friction;               // √(μA·μB), splat
    f32 restitution;           // the larger of the two materials'
    V4 negativeBaumgarteRate;  // −(β·invH), splat
    V4 allowedPenetration;     // splat
    V4 restitutionCut;         // splat
    f32 invH;
};

PairData2 pairData2(const Manifold& manifold, const ContactConstants& constants) {
    const ContactRecord& record = *manifold.record;
    const auto& bodyA = static_cast<const RigidBody&>(*record.bodyA);
    const auto& bodyB = static_cast<const RigidBody&>(*record.bodyB);
    PairData2 pair;

    pair.massFrameA = massFrame(bodyA);
    pair.massFrameB = massFrame(bodyB);
    pair.localCentreA = V4::from(bodyA.localCenterOfMass());
    pair.localCentreB = V4::from(bodyB.localCenterOfMass());
    pair.linearVelocityA = V4::from(bodyA.linearVelocity);
    pair.angularVelocityA = V4::from(bodyA.angularVelocity);
    pair.linearVelocityB = V4::from(bodyB.linearVelocity);
    pair.angularVelocityB = V4::from(bodyB.angularVelocity);
    pair.islandSlotA = bodyA.islandSlot;
    pair.islandSlotB = bodyB.islandSlot;
    const ManifoldPoint& firstPoint = manifold.points[0];
    const Material& materialA = materialOf(bodyA, firstPoint.shapeA, firstPoint.key);
    const Material& materialB = materialOf(bodyB, firstPoint.shapeB, firstPoint.key);

    pair.friction = V4::splat(std::sqrt(materialA.friction * materialB.friction));
    pair.restitution =
        materialB.restitution - materialA.restitution >= 0.0f ? materialB.restitution : materialA.restitution;
    pair.negativeBaumgarteRate = V4::splat(-(constants.baumgarte * constants.invH));
    pair.allowedPenetration = V4::splat(constants.allowedPenetration);
    pair.restitutionCut = V4::splat(constants.restitutionCut);
    pair.invH = constants.invH;

    return pair;
}

// A two-body normal row (0x90BD90 / 0x90AA60): Jl = −n, JaA = (Δ/2 + rA) × −n,
// JaB = −n × (rB − Δ/2), Δ = (comB + rB) − (comA + rA), the bias as for one body with vn the
// relative velocity's
void normalRow2(NormalRow2& row, const PairData2& pair, V4 armA, V4 armB, V4 normal, V4 normalVelocity) {
    const V4 delta = (pair.massFrameB.centre + armB) - (pair.massFrameA.centre + armA);
    const V4 half = V4::splat(0.5f) * delta;
    const V4 negativeNormal = -normal;

    row.bias = normalBias(pair, delta, normal, normalVelocity);
    row.jl = negativeNormal;
    row.jaA = cross4(half + armA, negativeNormal);
    row.jaB = cross4(negativeNormal, armB - half);
}

}  // namespace

// Static body B, per point a normal row and two friction rows (0x90C6D0)
void setupContactPoints(Manifold& manifold, const ContactConstants& constants, SolverState& state, SolverRows& rows) {
    const PairData pair = pairData(manifold, constants);

    for (u32 i = 0; i < manifold.count; i++) {
        ManifoldPoint& point = manifold.points[i];
        NormalRow& normalRow = rows.normals.emplace_back();
        FrictionRow& friction1 = rows.frictions.emplace_back();
        FrictionRow& friction2 = rows.frictions.emplace_back();
        const V4 offset = V4::from(point.localA) - pair.localCentreA;
        const V4 armA = arm(pair.massFrameA.rotation, offset);
        const V4 normal = V4::from(point.normal);

        // A's point velocity, negated (B is static), and its part along the normal
        const V4 relativeVelocity = -(pair.linearVelocity + cross4(pair.angularVelocity, armA));
        const V4 normalVelocity = dot4(normal, relativeVelocity);

        // The tangent: the sliding direction, or any perpendicular when it's under 1e−3
        const V4 slide = relativeVelocity - normalVelocity * normal;
        const V4 slideLengthSquared = dot4(slide, slide);
        const V4 tangentSeed = selectLess(slideLengthSquared - V4::splat(kMinimumSlideLengthSquared), V4::splat(0.0f),
                                          perpendicular(normal), slide);

        normalRow.slot = state.nextSlot++;
        point.rowSlot = normalRow.slot;
        friction1.slot = state.nextSlot++;
        friction2.slot = state.nextSlot++;
        state.lambda.resize(state.nextSlot);

        const V4 tangent1 = (V4::splat(1.0f) / sqrt4(dot4(tangentSeed, tangentSeed))) * tangentSeed;
        const V4 tangent2 = cross4(normal, tangent1);

        friction1.body = friction2.body = normalRow.body = pair.islandSlotA;
        friction1.other = friction2.other = normalRow.other = pair.islandSlotB;
        friction1.jl = tangent1;
        friction1.ja = cross4(armA, tangent1);
        friction1.mu = pair.friction;
        friction1.normalSlot = normalRow.slot;

        friction2.jl = tangent2;
        friction2.ja = cross4(armA, tangent2);
        friction2.mu = pair.friction;
        friction2.normalSlot = normalRow.slot;

        // The normal row: the warm start's λ, the bias, the Jacobians
        state.lambda[normalRow.slot] = V4::splat(point.impulse);
        const V4 delta = worldPoint(pair.frameB, V4::from(point.localB)) - (pair.massFrameA.centre + armA);
        normalRow.bias = normalBias(pair, delta, normal, normalVelocity);
        normalRow.jl = -normal;
        normalRow.ja = cross4(V4::splat(0.5f) * delta + armA, -normal);
        normalRow.patch = nullptr;
    }
}

// Static body B, per point a normal row and one patch row for the manifold (0x90B4C0)
void setupContactPatch(Manifold& manifold, const ContactConstants& constants, SolverState& state, SolverRows& rows) {
    const PairData pair = pairData(manifold, constants);
    PatchRow& patch = rows.patches.emplace_back();
    patch.body = pair.islandSlotA;
    patch.other = pair.islandSlotB;
    patch.slot = state.nextSlot++;
    state.lambda.resize(state.nextSlot);
    V4 normalImpulseSum{0, 0, 0, 0};
    std::vector<V4> localOffsets(manifold.count);

    for (u32 i = 0; i < manifold.count; i++) {
        ManifoldPoint& point = manifold.points[i];
        NormalRow& normalRow = rows.normals.emplace_back();
        normalRow.body = pair.islandSlotA;
        normalRow.other = pair.islandSlotB;
        normalRow.slot = state.nextSlot++;
        state.lambda.resize(state.nextSlot);
        point.rowSlot = normalRow.slot;

        const V4 offset = V4::from(point.localA) - pair.localCentreA;
        localOffsets[i] = offset;
        const V4 armA = arm(pair.massFrameA.rotation, offset);
        const V4 relativeVelocity = -(pair.linearVelocity + cross4(pair.angularVelocity, armA));
        const V4 warmStartImpulse = V4::splat(point.impulse);

        state.lambda[normalRow.slot] = warmStartImpulse;
        normalImpulseSum = normalImpulseSum + warmStartImpulse;

        const V4 normal = V4::from(point.normal);
        normalRow.patch = &patch;
        const V4 delta = worldPoint(pair.frameB, V4::from(point.localB)) - (pair.massFrameA.centre + armA);
        normalRow.bias = normalBias(pair, delta, normal, dot4(normal, relativeVelocity));
        normalRow.jl = -normal;
        normalRow.ja = cross4(delta * V4::splat(0.5f) + armA, -normal);
    }

    // The patch: the points' centroid, their mean distance from it (at least 0.001 in sum), the
    // tangents from the first normal and the sliding at the centroid
    const V4 firstNormal = V4::from(manifold.points[0].normal);
    V4 centroidSum{0, 0, 0, 0};
    V4 pointCount{0, 0, 0, 0};
    std::vector<V4> worldPoints(manifold.count);

    for (u32 i = 0; i < manifold.count; i++) {
        worldPoints[i] = pair.massFrameA.centre + arm(pair.massFrameA.rotation, localOffsets[i]);
        pointCount = pointCount + V4::splat(1.0f);
        centroidSum = centroidSum + worldPoints[i];
    }

    const V4 inverseCount = (V4::splat(1.0f) / pointCount).masked();
    const V4 centroid = inverseCount * centroidSum;
    V4 spread{0, 0, 0, 0};

    for (u32 i = 0; i < manifold.count; i++) {
        const V4 fromCentroid = worldPoints[i] - centroid;
        spread = spread + sqrt4(dot4(fromCentroid, fromCentroid));
    }

    const V4 centroidArm = centroid - pair.massFrameA.centre;
    const V4 radius = max4(spread, V4::splat(kMinimumPatchSpread)) * inverseCount;
    const V4 negativeNormal = -firstNormal;
    V4 tangent1 = cross4(negativeNormal, pair.linearVelocity + cross4(pair.angularVelocity, centroidArm));

    if (isSmallSlide(tangent1)) {
        tangent1 = cross4(negativeNormal, V4{1, 0, 0, 0});
        if (isSmallSlide(tangent1)) tangent1 = cross4(negativeNormal, V4{0, 1, 0, 0});
    }

    tangent1 = tangent1 * (V4::splat(1.0f) / sqrt4(dot4(tangent1, tangent1)));
    const V4 tangent2 = cross4(negativeNormal, tangent1);

    patch.s = transpose({tangent1, tangent2, V4{0, 0, 0, 0}});
    patch.t = transpose({cross4(centroidArm, tangent1), cross4(centroidArm, tangent2), negativeNormal * radius});
    patch.mu = pair.friction;
    patch.sum = normalImpulseSum;
}

// Body B moving too, per point a type 1 normal and two type 7 frictions (0x90BD90)
void setupContactPoints2(Manifold& manifold, const ContactConstants& constants, SolverState& state, SolverRows& rows) {
    const PairData2 pair = pairData2(manifold, constants);

    // The frictions' bias (unread): the separation along the tangent times invH·−0
    const V4 frictionBiasFactor = V4::splat(pair.invH * -0.0f);
    auto frictionBias = [&](V4 delta, V4 tangent) {
        const V4 separationAlongTangent = dot4(delta, tangent) * frictionBiasFactor;
        return V4{separationAlongTangent.x, separationAlongTangent.y, separationAlongTangent.z,
                  std::numeric_limits<f32>::max()};
    };

    for (u32 i = 0; i < manifold.count; i++) {
        ManifoldPoint& point = manifold.points[i];
        NormalRow2& normalRow = rows.normals2.emplace_back();
        FrictionRow2& friction1 = rows.frictions2.emplace_back();
        FrictionRow2& friction2 = rows.frictions2.emplace_back();
        const V4 armA = arm(pair.massFrameA.rotation, V4::from(point.localA) - pair.localCentreA);
        const V4 armB = arm(pair.massFrameB.rotation, V4::from(point.localB) - pair.localCentreB);
        const V4 normal = V4::from(point.normal);

        // The relative velocity at the point, B's less A's
        const V4 relativeVelocity = (cross4(pair.angularVelocityB, armB) + pair.linearVelocityB) -
                                    (pair.linearVelocityA + cross4(pair.angularVelocityA, armA));
        const V4 normalTimesVelocity = normal * relativeVelocity;
        const V4 slide = relativeVelocity - normalTimesVelocity.sumYXZ() * normal;
        const V4 slideLengthSquared = dot4(slide, slide);
        const V4 tangentSeed = selectLess(slideLengthSquared - V4::splat(kMinimumSlideLengthSquared), V4::splat(0.0f),
                                          perpendicular(normal), slide);

        normalRow.slot = state.nextSlot++;
        point.rowSlot = normalRow.slot;
        friction1.slot = state.nextSlot++;
        friction2.slot = state.nextSlot++;
        state.lambda.resize(state.nextSlot);

        const V4 tangent1 = (V4::splat(1.0f) / sqrt4(dot4(tangentSeed, tangentSeed))) * tangentSeed;
        const V4 tangent2 = cross4(normal, tangent1);
        const V4 delta = (pair.massFrameB.centre + armB) - (pair.massFrameA.centre + armA);

        for (auto [frictionRow, tangent] : {std::pair{&friction1, tangent1}, std::pair{&friction2, tangent2}}) {
            frictionRow->body = pair.islandSlotA;
            frictionRow->other = pair.islandSlotB;
            frictionRow->bias = frictionBias(delta, tangent);
            frictionRow->jl = tangent;
            frictionRow->jaA = cross4(armA, tangent);
            frictionRow->jaB = cross4(tangent, armB);
            frictionRow->mu = pair.friction;
            frictionRow->normalSlot = normalRow.slot;
        }

        state.lambda[normalRow.slot] = V4::splat(point.impulse);
        normalRow.body = pair.islandSlotA;
        normalRow.other = pair.islandSlotB;
        normalRow2(normalRow, pair, armA, armB, normal, normalTimesVelocity.sumYXZ());
        normalRow.patch = nullptr;
    }
}

// Body B moving too, per point a type 1 normal and one type 5 patch for the manifold (0x90AA60)
void setupContactPatch2(Manifold& manifold, const ContactConstants& constants, SolverState& state, SolverRows& rows) {
    const PairData2 pair = pairData2(manifold, constants);
    PatchRow2& patch = rows.patches2.emplace_back();
    patch.body = pair.islandSlotA;
    patch.other = pair.islandSlotB;
    patch.slot = state.nextSlot++;
    state.lambda.resize(state.nextSlot);
    V4 normalImpulseSum{0, 0, 0, 0};
    std::vector<V4> localOffsets(manifold.count);

    for (u32 i = 0; i < manifold.count; i++) {
        ManifoldPoint& point = manifold.points[i];
        NormalRow2& normalRow = rows.normals2.emplace_back();
        normalRow.body = pair.islandSlotA;
        normalRow.other = pair.islandSlotB;
        normalRow.slot = state.nextSlot++;
        state.lambda.resize(state.nextSlot);
        point.rowSlot = normalRow.slot;

        const V4 offset = V4::from(point.localA) - pair.localCentreA;
        localOffsets[i] = offset;
        const V4 armA = arm(pair.massFrameA.rotation, offset);
        const V4 armB = arm(pair.massFrameB.rotation, V4::from(point.localB) - pair.localCentreB);
        const V4 relativeVelocity = (cross4(pair.angularVelocityB, armB) + pair.linearVelocityB) -
                                    (cross4(pair.angularVelocityA, armA) + pair.linearVelocityA);
        const V4 warmStartImpulse = V4::splat(point.impulse);

        normalImpulseSum = warmStartImpulse + normalImpulseSum;
        state.lambda[normalRow.slot] = warmStartImpulse;

        const V4 normal = V4::from(point.normal);
        normalRow2(normalRow, pair, armA, armB, normal, dot4(normal, relativeVelocity));
        normalRow.patch = &patch;
    }

    // The patch: as for one body, about the centroid of A's points, the sliding the one of A's
    // centroid point relative to B's
    const V4 firstNormal = V4::from(manifold.points[0].normal);
    V4 centroidSum{0, 0, 0, 0};
    V4 pointCount{0, 0, 0, 0};
    std::vector<V4> worldPoints(manifold.count);

    for (u32 i = 0; i < manifold.count; i++) {
        pointCount = pointCount + V4::splat(1.0f);
        worldPoints[i] = pair.massFrameA.centre + arm(pair.massFrameA.rotation, localOffsets[i]);
        centroidSum = centroidSum + worldPoints[i];
    }

    const V4 inverseCount = (V4::splat(1.0f) / pointCount).masked();
    const V4 centroid = inverseCount * centroidSum;
    V4 spread{0, 0, 0, 0};

    for (u32 i = 0; i < manifold.count; i++) {
        const V4 fromCentroid = worldPoints[i] - centroid;
        spread = spread + sqrt4(dot4(fromCentroid, fromCentroid));
    }

    const V4 centroidArmA = centroid - pair.massFrameA.centre;
    const V4 centroidArmB = centroid - pair.massFrameB.centre;
    const V4 radius = max4(spread, V4::splat(kMinimumPatchSpread)) * inverseCount;
    const V4 negativeNormal = -firstNormal;
    const V4 relativeVelocity = (cross4(pair.angularVelocityA, centroidArmA) + pair.linearVelocityA) -
                                (cross4(pair.angularVelocityB, centroidArmB) + pair.linearVelocityB);
    V4 tangent1 = cross4(negativeNormal, relativeVelocity);

    if (isSmallSlide(tangent1)) {
        tangent1 = cross4(negativeNormal, V4{1, 0, 0, 0});
        if (isSmallSlide(tangent1)) tangent1 = cross4(negativeNormal, V4{0, 1, 0, 0});
    }

    tangent1 = tangent1 * (V4::splat(1.0f) / sqrt4(dot4(tangent1, tangent1)));
    const V4 tangent2 = cross4(negativeNormal, tangent1);
    const V4 twist = negativeNormal * radius;

    patch.s = transpose({tangent1, tangent2, V4{0, 0, 0, 0}});
    patch.ta = transpose({cross4(centroidArmA, tangent1), cross4(centroidArmA, tangent2), twist});
    patch.tb = transpose({cross4(centroidArmB, -tangent1), cross4(centroidArmB, -tangent2), -twist});
    patch.mu = pair.friction;
    patch.sum = normalImpulseSum;
}

// The prepare and solve routines of the rows. Each mirrors one routine of the exe (the address on its comment or in
// Solver.h) with its packed operations in order, so an expression keeps the shape the exe has. Legend: `lambda` is the
// row's impulse block (state.lambda[row.slot]), `warmStart` its value at the start (applied to the velocities by the
// prepare), `previousLambda` its value before an iteration, `impulse` the iteration's change Δ; A and B are the two
// bodies of a two-body row (row.body, row.other), `invMass` the splat inverse mass and `invInertia` the world inverse
// inertia of the body; K is the row's effective mass inverse, `jl` / `ja` the linear and angular Jacobian.
namespace {

// 0x951A60: K = (M·Ja)·Ja + (invm·Jl)·Jl (summed (y + x) + z each, angular first), Meff = 1/(−K)
// splat; the warm start V += (Jl·invm)·λ0, ω += (M·Ja)·λ0
template <typename Row>
void prepare1D(Row& row, SolverState& state) {
    const M34& invInertia = state.invInertia[row.body];
    const V4 invMass = state.invMass[row.body];
    const V4 linearTerm = row.jl * (invMass * row.jl);
    const V4 angularTerm = mulRows(invInertia, row.ja) * row.ja;
    const V4 inverseEffectiveMass = angularTerm.sumYXZ() + linearTerm.sumYXZ();

    row.meff = V4::splat((V4::splat(1.0f) / -inverseEffectiveMass).x);
    const V4 warmStart = state.lambda[row.slot];
    state.linear[row.body] = warmStart * (row.jl * invMass) + state.linear[row.body];
    state.angular[row.body] = warmStart * mulRows(invInertia, row.ja) + state.angular[row.body];
}

// J·V for a 1D row: (ω·Ja) + (Jl·v), each summed (y + x) + z, splat
template <typename Row>
V4 jv1D(const Row& row, const SolverState& state) {
    const V4 linearTerm = row.jl * state.linear[row.body];
    const V4 angularTerm = state.angular[row.body] * row.ja;
    return V4::splat((angularTerm.sumYXZ() + linearTerm.sumYXZ()).x);
}

template <typename Row>
void apply1D(const Row& row, SolverState& state, V4 impulse) {
    state.linear[row.body] = (row.jl * state.invMass[row.body]) * impulse + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], row.ja) * impulse + state.angular[row.body];
}

// 0x953C30: the patch's J·V, lane by lane (the transposed rows through v and ω)
V4 jvPatch(const PatchRow& row, const SolverState& state) {
    return mulRows(row.s, state.linear[row.body]) + mulRows(row.t, state.angular[row.body]);
}

// The patch's impulse into the body: v += Sᵀ(invm·Δ), ω += M·(Tᵀ·Δ), the transposed sums (y + x) + z
void applyPatch(const PatchRow& row, SolverState& state, V4 impulse) {
    const V4 scaledImpulse = state.invMass[row.body] * impulse;
    state.linear[row.body] = rowDots(row.s, scaledImpulse) + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.t, impulse)) + state.angular[row.body];
}

// A two-body 1D row's impulse Δ: vA += (invmA·Jl)·Δ, ωA += (MA·JaA)·Δ, vB += (invmB·−Jl)·Δ,
// ωB += (MB·JaB)·Δ
template <typename Row>
void apply2D(const Row& row, SolverState& state, V4 impulse) {
    const V4 linearA = state.invMass[row.body] * row.jl;
    const V4 angularA = mulRows(state.invInertia[row.body], row.jaA);
    const V4 linearB = state.invMass[row.other] * -row.jl;
    const V4 angularB = mulRows(state.invInertia[row.other], row.jaB);

    state.linear[row.body] = linearA * impulse + state.linear[row.body];
    state.angular[row.body] = angularA * impulse + state.angular[row.body];
    state.linear[row.other] = linearB * impulse + state.linear[row.other];
    state.angular[row.other] = angularB * impulse + state.angular[row.other];
}

// The two bodies' patch impulse (0x9532D0's warm start, 0x953CB0): vA += Sᵀ(invmA·Δ),
// ωA += MA·(TAᵀ·Δ), vB += −Sᵀ(invmB·Δ), ωB += MB·(TBᵀ·Δ)
void applyPatch2(const PatchRow2& row, SolverState& state, V4 impulse) {
    state.linear[row.body] = state.linear[row.body] + rowDots(row.s, state.invMass[row.body] * impulse);
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.ta, impulse)) + state.angular[row.body];
    state.linear[row.other] = state.linear[row.other] + -rowDots(row.s, state.invMass[row.other] * impulse);
    state.angular[row.other] =
        mulRows(state.invInertia[row.other], rowDots(row.tb, impulse)) + state.angular[row.other];
}

// 0x953B30: ((S·vA + TA·ωA) − S·vB) + TB·ωB
V4 jvPatch2(const PatchRow2& row, const SolverState& state) {
    return ((mulRows(row.s, state.linear[row.body]) + mulRows(row.ta, state.angular[row.body])) -
            mulRows(row.s, state.linear[row.other])) +
           mulRows(row.tb, state.angular[row.other]);
}

}  // namespace

void prepareRow(NormalRow& row, SolverState& state) { prepare1D(row, state); }

void prepareRow(FrictionRow& row, SolverState& state) { prepare1D(row, state); }

void prepareRow(PatchRow& row, SolverState& state) {
    const V4 invMass = state.invMass[row.body];
    const M34 massDiagonal{V4{1, 0, 0, 0} * invMass, V4{0, 1, 0, 0} * invMass, V4{0, 0, 1, 0} * invMass};

    // K = T·M·Tᵀ + S·invm·Sᵀ (0x88C560 twice for each), its third row and column cleared
    const M34 linearBlock = mulBA(mulBA(row.s, massDiagonal), transpose(row.s));
    const M34 angularBlock = mulBA(mulBA(row.t, state.invInertia[row.body]), transpose(row.t));
    M34 inverseEffectiveMass{angularBlock.r0 + linearBlock.r0, angularBlock.r1 + linearBlock.r1,
                             angularBlock.r2 + linearBlock.r2};
    const V4 keepTangentLanes{1, 1, 0, 0};

    inverseEffectiveMass.r0 = keepTangentLanes * inverseEffectiveMass.r0;
    inverseEffectiveMass.r1 = keepTangentLanes * inverseEffectiveMass.r1;
    inverseEffectiveMass.r2 = V4{0, 0, 1, 0} * inverseEffectiveMass.r2;

    // The twist's term kept apart: the row (0, 0, ±invm, 0) to invert, then (0, 0, 1/|K22|, 0)
    const V4 inverseTwist = V4::splat(1.0f) / sqrt4(dot4(inverseEffectiveMass.r2, inverseEffectiveMass.r2));
    inverseEffectiveMass.r2 = (inverseTwist * inverseEffectiveMass.r2) * invMass;
    inverseEffectiveMass = inverse3(inverseEffectiveMass);
    inverseEffectiveMass.r2 = inverseTwist * V4{0, 0, 1, 0};
    row.k = inverseEffectiveMass;
    row.sum = V4::splat(0.0f);
    applyPatch(row, state, state.lambda[row.slot]);
}

void prepareRow(NormalRow2& row, SolverState& state) {
    // K = (angA + invmA·|Jl|²) + (angB + invmB·|Jl|²), Meff = −(1/K) splat
    const V4 linearLengthSquared = (row.jl * row.jl).sumYXZ();
    const V4 angularTermA = mulRows(state.invInertia[row.body], row.jaA) * row.jaA;
    const V4 angularTermB = mulRows(state.invInertia[row.other], row.jaB) * row.jaB;
    const V4 inverseEffectiveMass = (angularTermA.sumYXZ() + state.invMass[row.body] * linearLengthSquared) +
                                    (angularTermB.sumYXZ() + state.invMass[row.other] * linearLengthSquared);

    row.meff = -V4::splat((V4::splat(1.0f) / inverseEffectiveMass).x);
    const V4 warmStart = state.lambda[row.slot];
    apply2D(row, state, warmStart);
}

template <typename Row>
void prepare2D(Row& row, SolverState& state) {
    // 0x951670: K = ((angA + linA) + linB) + angB, Meff = 1/(−K) splat
    const V4 linearTermA = row.jl * (state.invMass[row.body] * row.jl);
    const V4 linearTermB = row.jl * (state.invMass[row.other] * row.jl);
    const V4 angularTermA = mulRows(state.invInertia[row.body], row.jaA) * row.jaA;
    const V4 angularTermB = mulRows(state.invInertia[row.other], row.jaB) * row.jaB;
    const V4 inverseEffectiveMass =
        ((angularTermA.sumYXZ() + linearTermA.sumYXZ()) + linearTermB.sumYXZ()) + angularTermB.sumYXZ();

    row.meff = V4::splat((V4::splat(1.0f) / -inverseEffectiveMass).x);
    apply2D(row, state, state.lambda[row.slot]);
}

void prepareRow(FrictionRow2& row, SolverState& state) { prepare2D(row, state); }

void prepareRow(PatchRow2& row, SolverState& state) {
    auto massDiagonalOf = [](V4 invMass) {
        return M34{V4{1, 0, 0, 0} * invMass, V4{0, 1, 0, 0} * invMass, V4{0, 0, 1, 0} * invMass};
    };

    auto addBlocks = [](const M34& blockA, const M34& blockB) {
        return M34{blockA.r0 + blockB.r0, blockA.r1 + blockB.r1, blockA.r2 + blockB.r2};
    };

    // K = ((TA·MA·TAᵀ + S·invmA·Sᵀ) + S·invmB·Sᵀ) + TB·MB·TBᵀ (0x88C560 twice for each)
    M34 inverseEffectiveMass = mulBA(mulBA(row.s, massDiagonalOf(state.invMass[row.body])), transpose(row.s));
    inverseEffectiveMass =
        addBlocks(mulBA(mulBA(row.ta, state.invInertia[row.body]), transpose(row.ta)), inverseEffectiveMass);
    inverseEffectiveMass = addBlocks(inverseEffectiveMass,
                                     mulBA(mulBA(row.s, massDiagonalOf(state.invMass[row.other])), transpose(row.s)));
    inverseEffectiveMass =
        addBlocks(inverseEffectiveMass, mulBA(mulBA(row.tb, state.invInertia[row.other]), transpose(row.tb)));
    const V4 keepTangentLanes{1, 1, 0, 0};
    inverseEffectiveMass.r0 = keepTangentLanes * inverseEffectiveMass.r0;
    inverseEffectiveMass.r1 = keepTangentLanes * inverseEffectiveMass.r1;
    inverseEffectiveMass.r2 = V4{0, 0, 1, 0} * inverseEffectiveMass.r2;

    // The twist's term kept apart, as for one body, with both inverse masses
    const V4 inverseTwist = V4::splat(1.0f) / sqrt4(dot4(inverseEffectiveMass.r2, inverseEffectiveMass.r2));
    inverseEffectiveMass.r2 =
        (state.invMass[row.body] + state.invMass[row.other]) * (inverseTwist * inverseEffectiveMass.r2);
    inverseEffectiveMass = inverse3(inverseEffectiveMass);
    inverseEffectiveMass.r2 = inverseTwist * V4{0, 0, 1, 0};
    row.k = inverseEffectiveMass;
    row.sum = V4::splat(0.0f);
    applyPatch2(row, state, state.lambda[row.slot]);
}

void solveRow(NormalRow& row, SolverState& state) {
    const V4 previousLambda = state.lambda[row.slot];
    const V4 jvAndBias = jv1D(row, state) + row.bias;
    const V4 newLambda = max4(row.meff * jvAndBias + previousLambda, V4::splat(0.0f));

    apply1D(row, state, newLambda - previousLambda);
    if (row.patch) row.patch->sum = row.patch->sum + newLambda;
    state.lambda[row.slot] = newLambda;
}

void solveRow(FrictionRow& row, SolverState& state) {
    const V4 limit = row.mu * state.lambda[row.normalSlot];
    const V4 previousLambda = state.lambda[row.slot];
    const V4 newLambda = max4(min4(-jv1D(row, state) * row.meff + previousLambda, limit), -limit);

    apply1D(row, state, previousLambda - newLambda);
    state.lambda[row.slot] = newLambda;
}

void solveRow(NormalRow2& row, SolverState& state) {
    // ((linB + linA) + (angB + angA)) splat, plus the bias
    const V4 linearTermA = state.linear[row.body] * row.jl;
    const V4 angularTermA = row.jaA * state.angular[row.body];
    const V4 linearTermB = -row.jl * state.linear[row.other];
    const V4 angularTermB = row.jaB * state.angular[row.other];
    const V4 jvAndBias =
        V4::splat(((linearTermB.sumYXZ() + linearTermA.sumYXZ()) + (angularTermB.sumYXZ() + angularTermA.sumYXZ())).x) +
        row.bias;
    const V4 previousLambda = state.lambda[row.slot];
    const V4 newLambda = max4(row.meff * jvAndBias + previousLambda, V4::splat(0.0f));

    apply2D(row, state, newLambda - previousLambda);
    if (row.patch) row.patch->sum = newLambda + row.patch->sum;
    state.lambda[row.slot] = newLambda;
}

void solveRow(FrictionRow2& row, SolverState& state) {
    // ((angA + linA) + (angB + linB)) splat
    const V4 limit = row.mu * state.lambda[row.normalSlot];
    const V4 linearTermA = row.jl * state.linear[row.body];
    const V4 angularTermA = row.jaA * state.angular[row.body];
    const V4 linearTermB = state.linear[row.other] * -row.jl;
    const V4 angularTermB = row.jaB * state.angular[row.other];
    const V4 jacobianVelocity =
        V4::splat(((angularTermA.sumYXZ() + linearTermA.sumYXZ()) + (angularTermB.sumYXZ() + linearTermB.sumYXZ())).x);
    const V4 previousLambda = state.lambda[row.slot];
    const V4 newLambda = max4(min4(-jacobianVelocity * row.meff + previousLambda, limit), -limit);

    apply2D(row, state, previousLambda - newLambda);
    state.lambda[row.slot] = newLambda;
}

void solveRow(PatchRow2& row, SolverState& state) {
    const V4 previousLambda = state.lambda[row.slot];
    V4 newLambda = -mulRows(row.k, jvPatch2(row, state)) + previousLambda;
    const V4 length = sqrt4(dot4(newLambda, newLambda));
    const V4 limit = row.mu * row.sum;

    row.sum = V4::splat(0.0f);
    if (limit.x < length.x && limit.y < length.y && limit.z < length.z) newLambda = newLambda * (limit / length);
    const V4 delta = newLambda - previousLambda;
    applyPatch2(row, state, delta);
    state.lambda[row.slot] = previousLambda + delta;
}

void solveRow(PatchRow& row, SolverState& state) {
    const V4 previousLambda = state.lambda[row.slot];
    const V4 limit = row.mu * row.sum;
    row.sum = V4::splat(0.0f);
    V4 newLambda = previousLambda + mulRows(row.k, -jvPatch(row, state));
    const V4 length = sqrt4(dot4(newLambda, newLambda));
    if (limit.x < length.x && limit.y < length.y && limit.z < length.z) newLambda = newLambda * (limit / length);
    const V4 delta = newLambda - previousLambda;
    applyPatch(row, state, delta);
    state.lambda[row.slot] = previousLambda + delta;
}

// --- the joints' rows --------------------------------------------------------------------------

namespace {

M34 massDiagonal(V4 invMass) { return {invMass * V4{1, 0, 0, 0}, V4{0, 1, 0, 0} * invMass, V4{0, 0, 1, 0} * invMass}; }

M34 addBlocks(const M34& blockA, const M34& blockB) {
    return {blockA.r0 + blockB.r0, blockA.r1 + blockB.r1, blockA.r2 + blockB.r2};
}

// J·M·Jᵀ through 0x88C560 twice (mulBA(J, M), then with Jᵀ)
M34 sandwich(const M34& jacobian, const M34& invInertia) {
    return mulBA(mulBA(jacobian, invInertia), transpose(jacobian));
}

// The bias's three lanes, w cleared (MOVSS of a zero, SHUFPS 0x24)
V4 biasXyz(V4 bias) { return {bias.x, bias.y, bias.z, 0}; }

// A bounded row's bias with its lane w replaced by x (MOVSS of itself, SHUFPS 0x24)
V4 biasWFromX(V4 bias) { return {bias.x, bias.y, bias.z, bias.x}; }

// M·v as (r0·v.x + r1·v.y) + r2·v.z (the same values as mulRows)
V4 mulMatrixVector(const M34& matrix, V4 vector) {
    return (matrix.r0 * vector.xxxx() + matrix.r1 * vector.yyyy()) + matrix.r2 * vector.zzzz();
}

// The hinge's angular K⁻¹ (0x950230, 0x94FB10): diag(0, 1/k1, 1/k2), each inverse masked (k1, k2 are
// angularK1, angularK2 below)
M34 angularInverse(V4 angularK1, V4 angularK2) {
    const V4 inverse1 = (V4::splat(1.0f) / angularK1).masked();
    const V4 inverse2 = (V4::splat(1.0f) / angularK2).masked();
    return {V4{0, 0, 0, 0}, V4{0, inverse1.x, 0, 0}, V4{0, 0, inverse2.x, 0}};
}

}  // namespace

void prepareRow(BlockRow& row, SolverState& state) {
    const V4 warmStart = state.lambda[row.slot];
    const V4 invMass = state.invMass[row.body];
    const M34& invInertia = state.invInertia[row.body];

    row.k = inverse3(addBlocks(massDiagonal(invMass), sandwich(row.ja, invInertia)));
    state.linear[row.body] = invMass * warmStart + state.linear[row.body];
    state.angular[row.body] = mulRows(invInertia, rowDots(row.ja, warmStart)) + state.angular[row.body];
}

void prepareRow(BlockRow2& row, SolverState& state) {
    const V4 warmStart = state.lambda[row.slot];
    const V4 invMassA = state.invMass[row.body];
    const V4 invMassB = state.invMass[row.other];
    const M34& invInertiaA = state.invInertia[row.body];
    const M34& invInertiaB = state.invInertia[row.other];
    M34 inverseEffectiveMass = addBlocks(sandwich(row.jaA, invInertiaA), massDiagonal(invMassA));

    inverseEffectiveMass = addBlocks(massDiagonal(invMassB), inverseEffectiveMass);
    row.k = inverse3(addBlocks(sandwich(row.jaB, invInertiaB), inverseEffectiveMass));
    state.linear[row.body] = state.linear[row.body] + invMassA * warmStart;
    state.angular[row.body] = mulRows(invInertiaA, rowDots(row.jaA, warmStart)) + state.angular[row.body];
    state.linear[row.other] = state.linear[row.other] - invMassB * warmStart;
    state.angular[row.other] = mulRows(invInertiaB, rowDots(row.jaB, warmStart)) + state.angular[row.other];
}

void prepareRow(BoundedRow& row, SolverState& state) { prepare1D(row, state); }

void prepareRow(BoundedRow2& row, SolverState& state) { prepare2D(row, state); }

void prepareRow(HingeRow& row, SolverState& state) {
    const V4 warmStart = state.lambda[row.slot];
    const V4 invMass = state.invMass[row.body];
    const M34& invInertia = state.invInertia[row.body];

    row.k = inverse3(addBlocks(massDiagonal(invMass), sandwich(row.ja, invInertia)));

    // The two angular rows' axes: TA's columns 1 and 2
    const M34 angularAxes = transpose(row.ta);
    const f32 angularK1 = (angularAxes.r1 * mulMatrixVector(invInertia, angularAxes.r1)).hsumYXZ() + 0.0f;
    const f32 angularK2 = (angularAxes.r2 * mulMatrixVector(invInertia, angularAxes.r2)).hsumYXZ() + 0.0f;

    row.kAng = angularInverse(V4::splat(angularK1), V4::splat(angularK2));
    state.linear[row.body] = state.linear[row.body] + invMass * warmStart;
    state.angular[row.body] = mulRows(invInertia, rowDots(row.ja, warmStart)) + state.angular[row.body];
    state.angular[row.body] = mulRows(invInertia, rowDots(row.ta, row.lambdaAng)) + state.angular[row.body];
}

void prepareRow(HingeRow2& row, SolverState& state) {
    const V4 warmStart = state.lambda[row.slot];
    const V4 invMassA = state.invMass[row.body];
    const V4 invMassB = state.invMass[row.other];
    const M34& invInertiaA = state.invInertia[row.body];
    const M34& invInertiaB = state.invInertia[row.other];
    M34 inverseEffectiveMass = addBlocks(sandwich(row.jaA, invInertiaA), massDiagonal(invMassA));

    inverseEffectiveMass = addBlocks(massDiagonal(invMassB), inverseEffectiveMass);
    row.k = inverse3(addBlocks(sandwich(row.jaB, invInertiaB), inverseEffectiveMass));
    const M34 angularAxesA = transpose(row.ta);
    const M34 angularAxesB = transpose(row.tb);
    const f32 angularKA1 = (angularAxesA.r1 * mulMatrixVector(invInertiaA, angularAxesA.r1)).hsumYXZ() + 0.0f;
    const f32 angularKA2 = (angularAxesA.r2 * mulMatrixVector(invInertiaA, angularAxesA.r2)).hsumYXZ() + 0.0f;
    const f32 angularKB1 = (angularAxesB.r1 * mulMatrixVector(invInertiaB, angularAxesB.r1)).hsumYXZ();
    const f32 angularKB2 = (angularAxesB.r2 * mulMatrixVector(invInertiaB, angularAxesB.r2)).hsumYXZ();

    row.kAng = angularInverse(V4::splat(angularKA1 + angularKB1), V4::splat(angularKA2 + angularKB2));
    state.linear[row.body] = state.linear[row.body] + invMassA * warmStart;
    state.angular[row.body] = mulRows(invInertiaA, rowDots(row.jaA, warmStart)) + state.angular[row.body];
    state.linear[row.other] = state.linear[row.other] - invMassB * warmStart;
    state.angular[row.other] = mulRows(invInertiaB, rowDots(row.jaB, warmStart)) + state.angular[row.other];
    state.angular[row.body] = mulRows(invInertiaA, rowDots(row.ta, row.lambdaAng)) + state.angular[row.body];
    state.angular[row.other] = mulRows(invInertiaB, rowDots(row.tb, row.lambdaAng)) + state.angular[row.other];
}

void solveRow(BlockRow& row, SolverState& state) {
    // Δ = clamp(−K⁻¹·(b + (Ja·ω + v)), ±b.w); λ += Δ
    const V4 previousLambda = state.lambda[row.slot];
    const V4 bound = row.bias.wwww();
    const V4 jvAndBias = biasXyz(row.bias) + (mulRows(row.ja, state.angular[row.body]) + state.linear[row.body]);
    const V4 impulse = max4(min4(bound, -mulRows(row.k, jvAndBias)), -bound);

    state.linear[row.body] = state.invMass[row.body] * impulse + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.ja, impulse)) + state.angular[row.body];
    state.lambda[row.slot] = previousLambda + impulse;
}

void solveRow(BlockRow2& row, SolverState& state) {
    // 0x952E20: J·V = ((JA·ωA + vA) − vB) + JB·ωB
    const V4 previousLambda = state.lambda[row.slot];
    const V4 jacobianVelocity =
        ((mulRows(row.jaA, state.angular[row.body]) + state.linear[row.body]) - state.linear[row.other]) +
        mulRows(row.jaB, state.angular[row.other]);
    const V4 bound = row.bias.wwww();
    const V4 impulse = max4(min4(bound, -mulRows(row.k, biasXyz(row.bias) + jacobianVelocity)), -bound);

    state.linear[row.body] = state.invMass[row.body] * impulse + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.jaA, impulse)) + state.angular[row.body];
    state.linear[row.other] = state.linear[row.other] - state.invMass[row.other] * impulse;
    state.angular[row.other] =
        mulRows(state.invInertia[row.other], rowDots(row.jaB, impulse)) + state.angular[row.other];
    state.lambda[row.slot] = previousLambda + impulse;
}

void solveRow(BoundedRow& row, SolverState& state) {
    // Δ = clamp((Meff·(b' + J·V) + λ) − λ, ±b.w): the bound applies to each iteration's impulse
    const V4 previousLambda = state.lambda[row.slot];
    const V4 linearTerm = row.jl * state.linear[row.body];
    const V4 angularTerm = row.ja * state.angular[row.body];
    const V4 biasAndJv = biasWFromX(row.bias) + V4::splat((linearTerm.sumYXZ() + angularTerm.sumYXZ()).x);
    const V4 bound = row.bias.wwww();
    const V4 impulse = max4(min4(bound, (row.meff * biasAndJv + previousLambda) - previousLambda), -bound);

    apply1D(row, state, impulse);
    state.lambda[row.slot] = previousLambda + impulse;
}

void solveRow(BoundedRow2& row, SolverState& state) {
    // Δ = clamp(Meff·(b' + J·V), ±b.w), J·V = (angA + linA) + (angB + linB)
    const V4 previousLambda = state.lambda[row.slot];
    const V4 linearTermA = row.jl * state.linear[row.body];
    const V4 angularTermA = row.jaA * state.angular[row.body];
    const V4 linearTermB = state.linear[row.other] * -row.jl;
    const V4 angularTermB = row.jaB * state.angular[row.other];
    const V4 biasAndJv =
        biasWFromX(row.bias) +
        V4::splat(((angularTermA.sumYXZ() + linearTermA.sumYXZ()) + (angularTermB.sumYXZ() + linearTermB.sumYXZ())).x);
    const V4 bound = row.bias.wwww();
    const V4 impulse = max4(min4(bound, row.meff * biasAndJv), -bound);

    apply2D(row, state, impulse);
    state.lambda[row.slot] = previousLambda + impulse;
}

void solveRow(HingeRow& row, SolverState& state) {
    const V4 previousLambda = state.lambda[row.slot];

    // The anchor: Δ = −K⁻¹·((Ja·ω + v) + b)
    const V4 jvAndBias = (mulMatrixVector(row.ja, state.angular[row.body]) + state.linear[row.body]) + row.bias;
    const V4 impulse = -mulRows(row.k, jvAndBias);
    state.linear[row.body] = state.invMass[row.body] * impulse + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.ja, impulse)) + state.angular[row.body];
    const V4 newLambda = previousLambda + impulse;

    // The axis: Δa = −K⁻¹·(TA·ω + b), on ω only
    const V4 axisJvAndBias = mulMatrixVector(row.ta, state.angular[row.body]) + row.biasAng;
    const V4 axisImpulse = -mulRows(row.kAng, axisJvAndBias);
    state.angular[row.body] =
        mulRows(state.invInertia[row.body], rowDots(row.ta, axisImpulse)) + state.angular[row.body];
    row.lambdaAng = axisImpulse + row.lambdaAng;
    state.lambda[row.slot] = newLambda;
}

void solveRow(HingeRow2& row, SolverState& state) {
    const V4 previousLambda = state.lambda[row.slot];

    // 0x9506D0: ((JA·ωA + vA) − vB) + JB·ωB
    const V4 jacobianVelocity =
        ((mulRows(row.jaA, state.angular[row.body]) + state.linear[row.body]) - state.linear[row.other]) +
        mulRows(row.jaB, state.angular[row.other]);
    const V4 impulse = -mulRows(row.k, row.bias + jacobianVelocity);

    state.linear[row.body] = state.invMass[row.body] * impulse + state.linear[row.body];
    state.angular[row.body] = mulRows(state.invInertia[row.body], rowDots(row.jaA, impulse)) + state.angular[row.body];
    state.linear[row.other] = state.linear[row.other] - state.invMass[row.other] * impulse;
    state.angular[row.other] =
        mulRows(state.invInertia[row.other], rowDots(row.jaB, impulse)) + state.angular[row.other];
    const V4 newLambda = impulse + previousLambda;

    // 0x9505F0: TB·ωB + TA·ωA
    const V4 axisJv = mulRows(row.tb, state.angular[row.other]) + mulRows(row.ta, state.angular[row.body]);
    const V4 axisImpulse = -mulRows(row.kAng, row.biasAng + axisJv);
    state.angular[row.body] =
        mulRows(state.invInertia[row.body], rowDots(row.ta, axisImpulse)) + state.angular[row.body];
    state.angular[row.other] =
        mulRows(state.invInertia[row.other], rowDots(row.tb, axisImpulse)) + state.angular[row.other];
    row.lambdaAng = axisImpulse + row.lambdaAng;
    state.lambda[row.slot] = newLambda;
}

}  // namespace LyN::MotionLibrary
