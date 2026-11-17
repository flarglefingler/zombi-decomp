#include "MotionLibrary/RigidBody.h"

#include <cmath>
#include <algorithm>

#include "MotionLibrary/Collision/contact_record.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/MotWorld.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Joints/constraint.h"
#include "CRuntime/Libm.h"

// The rigid body, the entity and the 3x3 helpers of the motion library (header: RigidBody.h).
// RigidBody: mass, centre of mass and inertia from the volumetric shapes, the sleep timer, the impulses and the
// integration step. Entity: the joints and bodies it owns, added to and taken out of the islands. The free
// functions at the end are the scalar 3x3 helpers (axisAngle, product, invert, angleAbout, quaternionOf).
//
// Was: RigidBody.cpp (RigidBody), Entity.cpp (Entity), Rotation.cpp (the 3x3 helpers).
// Specified in docs/formats/motion_library.md 4, 6 and 8.2; the inertia's off-diagonal sign is docs/known-bugs.md #73.

namespace LyN::MotionLibrary {

namespace {

using Inertia = Matrix3;

// The proxy state byte (+0x4B): the low nibble is the sleep state, the high nibble belongs to the world.
constexpr u8 kStateHighNibbleMask = 0xF0;       // keeps the high nibble, the sleep state cleared (awake): 0x8EBB80
constexpr u8 kStateKeepForAsleep = 0xF2;        // the mask before state 2 is or-ed in (0x8EC160)
constexpr u8 kStateKeepForReadyToSleep = 0xF1;  // the mask before state 1 is or-ed in (0x8ED270)
constexpr u8 kSleepStateReadyToSleep = 1;       // the still timer ran past the duration
constexpr u8 kSleepStateAsleep = 2;             // asleep: velocities zeroed, manifolds freed

// An angular speed at or below this does not turn the body (the float epsilon, 2^-23) (0x8EC3F0)
constexpr f32 kMinimumAngularSpeed = 1.1920929e-07f;

// 0x8E82F0: a determinant within this of 1 keeps the cofactors as they are (1e-6 as a float)
constexpr f32 kUnitDeterminantTolerance = 9.9999997e-07f;

// 0x8ED050: a trace of this size or more is inverted after scaling the matrix by kHugeInertiaScale, then scaled back
constexpr f32 kHugeInertiaTrace = 1e9f;
constexpr f32 kHugeInertiaScale = 1e-9f;

// 0x8E46E0: the index a body has in no entity
constexpr u32 kNoEntityIndex = ~0u;

// 0x8E8540: out.row_i = (l[i][0]·b.X + l[i][1]·b.Y) + l[i][2]·b.Z, lane by lane (out = l × b)
// (the same terms as the public product(left, right) below, kept as its own helper)
Inertia leftTimesRight(const Inertia& right, const Inertia& left) {
    Inertia out;

    for (int i = 0; i < 3; i++) {
        const Vec3& leftRow = left.row[i];
        out.row[i] = {(leftRow.x * right.row[0].x + leftRow.y * right.row[1].x) + leftRow.z * right.row[2].x,
                      (leftRow.x * right.row[0].y + leftRow.y * right.row[1].y) + leftRow.z * right.row[2].y,
                      (leftRow.x * right.row[0].z + leftRow.y * right.row[1].z) + leftRow.z * right.row[2].z};
    }

    return out;
}

Inertia scaled(const Inertia& matrix, f32 factor) {
    Inertia result;

    for (int i = 0; i < 3; i++) {
        result.row[i] = {matrix.row[i].x * factor, matrix.row[i].y * factor, matrix.row[i].z * factor};
    }

    return result;
}

// The rotation of an entry's local transform (the identity, 0xDB5A80, when it has none)
Inertia localRotation(const ShapeEntry& entry) {
    if (!entry.local) return {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  // 0xDB5A80

    return {{entry.local->x, entry.local->y, entry.local->z}};
}

Vec3 pointInBodyFrame(const ShapeEntry& entry, Vec3 point) {
    // ((c.x·X + c.y·Y) + c.z·Z) + T through the entry's local transform (0xDB5A80, the identity,
    // when it has none)
    static const Transform identity;

    return (entry.local ? *entry.local : identity).apply(point);
}

}  // namespace

RigidBody::RigidBody() : Body(kRigid) {}

u32 RigidBody::addShape(std::unique_ptr<Shape> shape, const Transform& local) {
    // 0x87ED80
    const u32 index = Body::addShape(std::move(shape), local);
    sumMass();

    if (keyframed()) {
        flags6E |= MassPending;
        return index;
    }

    updateCenter();
    updateInertia();
    flags6E &= u8(~MassPending);

    return index;
}

void RigidBody::setKeyframed(bool on) { Body::setKeyframed(on); }

void RigidBody::setShapeTransform(u32 entry, const Transform& local, bool update) {
    // 0x87F620
    Body::setShapeTransform(entry, local, update);

    if (update) keyframedMassProperties();
}

void RigidBody::keyframedMassProperties() {
    if (keyframed()) {
        flags6E |= MassPending;
        return;
    }

    updateCenter();
    updateInertia();
    flags6E &= u8(~MassPending);
}

const Matrix3& RigidBody::inertiaRead() {
    // 0x87FCB0
    if (flags6E & MassPending) {
        updateCenter();
        updateInertia();
        flags6E &= u8(~MassPending);
    }

    return inertia_;
}

void RigidBody::activate() {
    proxy.state &= kStateHighNibbleMask;
    sleepTimer = 0;
}

void RigidBody::deactivate() {
    proxy.state = u8((proxy.state & kStateKeepForAsleep) | kSleepStateAsleep);
    angularVelocity = {0, 0, 0};
    linearVelocity = {0, 0, 0};

    // Its contacts' manifolds freed (0x8FC7E0 on each record of its list)
    for (ContactRecord* record : records) record->clear();
}

void RigidBody::integrate(f32 dt) {
    Transform& frame = transform_;
    const Vec3 localCenter = centerOfMass_;

    // The centre of mass in the world: T + ((Y·cy + X·cx) + Z·cz) per component
    const Vec3 worldCenter{
        frame.t.x + ((frame.y.x * localCenter.y + frame.x.x * localCenter.x) + frame.z.x * localCenter.z),
        frame.t.y + ((frame.y.y * localCenter.y + frame.x.y * localCenter.x) + frame.z.y * localCenter.z),
        frame.t.z + ((frame.y.z * localCenter.y + frame.x.z * localCenter.x) + frame.z.z * localCenter.z)};
    const Vec3 omega = angularVelocity;
    const f32 speed = std::sqrt((omega.x * omega.x + omega.y * omega.y) + omega.z * omega.z);

    if (kMinimumAngularSpeed < speed) {
        const f32 angle = speed * dt;
        const f32 inverseSpeed = 1.0f / std::sqrt((omega.y * omega.y + omega.x * omega.x) + omega.z * omega.z);
        const Matrix3 step = axisAngle({omega.x * inverseSpeed, omega.y * inverseSpeed, omega.z * inverseSpeed}, angle);
        const Matrix3 turned = product({{frame.x, frame.y, frame.z}}, step);

        // Gram–Schmidt: X normalised, Y less its X part, Z = X × Y normalised, Y = Z × X
        Vec3 axisX = turned.row[0];
        Vec3 axisY = turned.row[1];
        const f32 inverseXLength = 1.0f / std::sqrt((axisX.y * axisX.y + axisX.x * axisX.x) + axisX.z * axisX.z);

        axisX = {axisX.x * inverseXLength, axisX.y * inverseXLength, axisX.z * inverseXLength};

        const f32 xyDot = (axisX.y * axisY.y + axisX.x * axisY.x) + axisX.z * axisY.z;
        axisY = {axisY.x - axisX.x * xyDot, axisY.y - axisX.y * xyDot, axisY.z - axisX.z * xyDot};

        Vec3 axisZ{axisX.y * axisY.z - axisX.z * axisY.y, axisX.z * axisY.x - axisX.x * axisY.z,
                   axisX.x * axisY.y - axisX.y * axisY.x};
        const f32 inverseZLength = 1.0f / std::sqrt((axisZ.y * axisZ.y + axisZ.x * axisZ.x) + axisZ.z * axisZ.z);

        axisZ = {axisZ.x * inverseZLength, axisZ.y * inverseZLength, axisZ.z * inverseZLength};
        axisY = {axisZ.y * axisX.z - axisZ.z * axisX.y, axisZ.z * axisX.x - axisX.z * axisZ.x,
                 axisX.y * axisZ.x - axisZ.y * axisX.x};

        frame.x = axisX;
        frame.y = axisY;
        frame.z = axisZ;
    }

    // T = (v·h + c_w) − R·c, R·c per component (Y·cy + X·cx) + Z·cz
    const Vec3 velocity = linearVelocity;
    const Vec3 movedCenter{velocity.x * dt + worldCenter.x, velocity.y * dt + worldCenter.y,
                           velocity.z * dt + worldCenter.z};

    frame.t = {movedCenter.x - ((frame.y.x * localCenter.y + frame.x.x * localCenter.x) + frame.z.x * localCenter.z),
               movedCenter.y - ((frame.y.y * localCenter.y + frame.x.y * localCenter.x) + frame.z.y * localCenter.z),
               movedCenter.z - ((frame.y.z * localCenter.y + frame.x.z * localCenter.x) + frame.z.z * localCenter.z)};
}

void RigidBody::updateSleepTimer(f32 dt, f32 duration, f32 linearThreshold, f32 angularThreshold) {
    const f32 linearLimit = sleepThresholds[0] == -1.0f ? linearThreshold : sleepThresholds[0];
    const f32 angularLimit = sleepThresholds[1] == -1.0f ? angularThreshold : sleepThresholds[1];
    const Vec3 velocity = linearVelocity;
    const Vec3 omega = angularVelocity;

    if (!(flags6E & NeverSleeps) &&
        (velocity.x * velocity.x + velocity.y * velocity.y) + velocity.z * velocity.z < linearLimit * linearLimit &&
        (omega.x * omega.x + omega.y * omega.y) + omega.z * omega.z < angularLimit * angularLimit) {
        sleepTimer = sleepTimer + dt;
        const f32 stillDuration = sleepThresholds[2] == -1.0f ? duration : sleepThresholds[2];

        if (stillDuration < sleepTimer) {
            proxy.state = u8((proxy.state & kStateKeepForReadyToSleep) | kSleepStateReadyToSleep);
        }

        return;
    }

    sleepTimer = 0;
    proxy.state &= kStateHighNibbleMask;
}

f32 RigidBody::volume() const {
    // 0x8EC100
    f32 total = 0;

    for (const ShapeEntry& entry : entries_) {
        if (entry.shape && (entry.flags & ShapeEntry::Volumetric)) total = entry.shape->volume() + total;
    }

    return total;
}

void RigidBody::sumMass() {
    // 0x87A360: the volumetric entries' masses in order; none (or 0): mass and inverse 0
    f32 totalMass = 0;

    for (const ShapeEntry& entry : entries_) {
        if ((entry.flags & ShapeEntry::Volumetric) && entry.shape) totalMass += entry.mass;
    }

    if (entries_.empty() || totalMass == 0.0f) {
        mass_ = inverseMass_ = 0;
        return;
    }

    mass_ = totalMass;
    inverseMass_ = 1.0f / totalMass;
}

void RigidBody::updateCenter() {
    // 0x8EC9A0: the volumetric shapes' centres in the body's frame weighed by their masses, × the
    // inverse mass
    Vec3 weightedSum{0, 0, 0};

    for (const ShapeEntry& entry : entries_) {
        if (!entry.shape || !(entry.flags & ShapeEntry::Volumetric)) continue;

        const Vec3 center = pointInBodyFrame(entry, entry.shape->centerOfMass());
        weightedSum = {center.x * entry.mass + weightedSum.x, center.y * entry.mass + weightedSum.y,
                       center.z * entry.mass + weightedSum.z};
    }

    centerOfMass_ = {inverseMass_ * weightedSum.x, weightedSum.y * inverseMass_, weightedSum.z * inverseMass_};
}

void RigidBody::updateInertia() {
    // 0x8ECB10: per volumetric entry, its unit inertia × its mass / its volume, the parallel-axis
    // term of its centre's offset d from the body's centre of mass added in the shape's frame,
    // with the off-diagonal terms' sign flipped (+m·d_i·d_j; docs/known-bugs.md #73), then turned
    // into the body's frame (Lᵀ·I·L) and summed; then the inverse (0x8ED050)
    if (!entries_.empty()) {
        inertia_ = {};

        for (const ShapeEntry& entry : entries_) {
            if (!entry.shape || !(entry.flags & ShapeEntry::Volumetric)) continue;

            Inertia shapeInertia = entry.shape->unitInertia();
            const f32 shapeVolume = entry.shape->volume();
            const f32 massPerVolume = shapeVolume != 0.0f ? entry.mass / shapeVolume : 0.0f;

            shapeInertia = scaled(shapeInertia, massPerVolume);
            const Vec3 center = pointInBodyFrame(entry, entry.shape->centerOfMass());
            const f32 dy = center.y - centerOfMass_.y;
            const f32 dx = center.x - centerOfMass_.x;
            const f32 dz = center.z - centerOfMass_.z;
            const f32 shapeMass = entry.mass;
            const f32 dy2 = dy * dy;
            const f32 dx2 = dx * dx;
            const f32 dz2 = dz * dz;

            shapeInertia.row[0].x = (dz2 + dy2) * shapeMass + shapeInertia.row[0].x;
            shapeInertia.row[1].y = (dz2 + dx2) * shapeMass + shapeInertia.row[1].y;
            shapeInertia.row[2].z = (dy2 + dx2) * shapeMass + shapeInertia.row[2].z;
            const f32 productXY = (dx * shapeMass) * dy + shapeInertia.row[0].y;
            const f32 productYZ = (dy * shapeMass) * dz + shapeInertia.row[1].z;
            const f32 productZX = (dz * shapeMass) * dx + shapeInertia.row[2].x;

            shapeInertia.row[0].y = shapeInertia.row[1].x = productXY;
            shapeInertia.row[1].z = shapeInertia.row[2].y = productYZ;
            shapeInertia.row[0].z = shapeInertia.row[2].x = productZX;
            const Inertia rotation = localRotation(entry);
            const Inertia rotationTransposed{{{rotation.row[0].x, rotation.row[1].x, rotation.row[2].x},
                                              {rotation.row[0].y, rotation.row[1].y, rotation.row[2].y},
                                              {rotation.row[0].z, rotation.row[1].z, rotation.row[2].z}}};

            // I × L, then Lᵀ × that
            const Inertia bodyFrameInertia = leftTimesRight(leftTimesRight(rotation, shapeInertia), rotationTransposed);

            for (int row = 0; row < 3; row++) {
                inertia_.row[row].x = inertia_.row[row].x + bodyFrameInertia.row[row].x;
                inertia_.row[row].y = inertia_.row[row].y + bodyFrameInertia.row[row].y;
                inertia_.row[row].z = inertia_.row[row].z + bodyFrameInertia.row[row].z;
            }
        }
    }

    // 0x8ED050: zero trace ((I11 + I00) + I22): no inverse; at 1e9 or more, inverted at 1e−9
    const f32 trace = (inertia_.row[1].y + inertia_.row[0].x) + inertia_.row[2].z;

    if (trace == 0.0f) {
        inverseInertia_ = {};
    } else if (kHugeInertiaTrace <= std::fabs(trace)) {
        inverseInertia_ = scaled(invert(scaled(inertia_, kHugeInertiaScale)), kHugeInertiaScale);
    } else {
        inverseInertia_ = invert(inertia_);
    }
}

void RigidBody::applyLinearImpulse(Vec3 impulse) {
    // 0x8EBEE0: unless keyframed (proxy +0x4A bit 3), v += j × the inverse mass, in its order
    if (proxy.flags & Proxy::Keyframed) return;

    const f32 velocityScale = inverseMass_;
    linearVelocity.y = impulse.y * velocityScale + linearVelocity.y;
    linearVelocity.z = impulse.z * velocityScale + linearVelocity.z;
    linearVelocity.x = linearVelocity.x + impulse.x * velocityScale;
}

void RigidBody::applyImpulse(Vec3 impulse, Vec3 point) {
    // 0x8EBCA0, in its order
    if (proxy.flags & Proxy::Keyframed) return;

    const f32 velocityScale = inverseMass_;
    linearVelocity.y = impulse.y * velocityScale + linearVelocity.y;
    linearVelocity.z = impulse.z * velocityScale + linearVelocity.z;
    linearVelocity.x = linearVelocity.x + impulse.x * velocityScale;

    // 0x8E86F0: tmp[i][j] = (R[0][i]·I[0][j] + R[1][i]·I[1][j]) + R[2][i]·I[2][j]; then 0x8E8540:
    // M = tmp × R
    const Vec3 rotationRows[3] = {transform_.x, transform_.y, transform_.z};
    const Inertia& bodyInverseInertia = inverseInertia_;
    auto component = [](const Vec3& vector, int index) {
        return index == 0 ? vector.x : index == 1 ? vector.y : vector.z;
    };

    Inertia transposedRotationTimesInertia;

    for (int i = 0; i < 3; i++) {
        Vec3& out = transposedRotationTimesInertia.row[i];
        out.x = (component(rotationRows[0], i) * bodyInverseInertia.row[0].x +
                 component(rotationRows[1], i) * bodyInverseInertia.row[1].x) +
                component(rotationRows[2], i) * bodyInverseInertia.row[2].x;
        out.y = (component(rotationRows[0], i) * bodyInverseInertia.row[0].y +
                 component(rotationRows[1], i) * bodyInverseInertia.row[1].y) +
                component(rotationRows[2], i) * bodyInverseInertia.row[2].y;
        out.z = (component(rotationRows[0], i) * bodyInverseInertia.row[0].z +
                 component(rotationRows[1], i) * bodyInverseInertia.row[1].z) +
                component(rotationRows[2], i) * bodyInverseInertia.row[2].z;
    }

    const Inertia worldInverseInertia =
        product(transposedRotationTimesInertia, {{transform_.x, transform_.y, transform_.z}});

    // The centre of mass in the world: ((R[1]·c.y + R[0]·c.x) + R[2]·c.z) + t, lane by lane
    const Vec3& localCenter = centerOfMass_;
    const Vec3& translation = transform_.t;
    const Vec3 worldCenter = {
        ((rotationRows[1].x * localCenter.y + rotationRows[0].x * localCenter.x) + rotationRows[2].x * localCenter.z) +
            translation.x,
        ((rotationRows[1].y * localCenter.y + rotationRows[0].y * localCenter.x) + rotationRows[2].y * localCenter.z) +
            translation.y,
        ((rotationRows[1].z * localCenter.y + rotationRows[0].z * localCenter.x) + rotationRows[2].z * localCenter.z) +
            translation.z};
    const Vec3 lever = {point.x - worldCenter.x, point.y - worldCenter.y, point.z - worldCenter.z};
    const Vec3 torque = {impulse.z * lever.y - impulse.y * lever.z, impulse.x * lever.z - impulse.z * lever.x,
                         impulse.y * lever.x - impulse.x * lever.y};
    const Inertia& inverse = worldInverseInertia;

    angularVelocity.x =
        ((inverse.row[1].x * torque.y + inverse.row[0].x * torque.x) + inverse.row[2].x * torque.z) + angularVelocity.x;
    angularVelocity.y =
        angularVelocity.y + ((inverse.row[1].y * torque.y + inverse.row[0].y * torque.x) + inverse.row[2].y * torque.z);
    angularVelocity.z =
        angularVelocity.z + ((inverse.row[0].z * torque.x + inverse.row[1].z * torque.y) + inverse.row[2].z * torque.z);
}

void RigidBody::setMass(f32 newMass) {
    // 0x880160 -> 0x8EC930: each volumetric entry's mass × (m / the old mass); the body woken
    const f32 oldMass = mass_;

    for (ShapeEntry& entry : entries_) {
        if (entry.shape && (entry.flags & ShapeEntry::Volumetric)) entry.mass = entry.mass * (newMass / oldMass);
    }

    mass_ = newMass;
    inverseMass_ = 1.0f / newMass;
    updateInertia();

    if (World* owningWorld = world()) owningWorld->wakeBody(*this);
}

void RigidBody::setShapeDensity(u32 index, f32 density) {
    // 0x87B210
    ShapeEntry& entry = entries_[index];
    entry.mass = entry.shape->volume() * density;
    sumMass();

    if (!keyframed()) {
        updateCenter();
        updateInertia();
        flags6E &= u8(~MassPending);
    } else {
        flags6E |= MassPending;
    }

    if (World* owningWorld = world()) owningWorld->wakeBody(*this);
}

void RigidBody::setLocalCenterOfMass(Vec3 centerOfMass) {
    // 0x880050: the centre only (the inertia stays about the old one); the caller wakes the body
    centerOfMass_ = centerOfMass;
}

Entity::Entity(std::string name) : name_(std::move(name)) {}

// The joints left (their bodies may be gone) are freed without unlinking: the engine removes its
// bodies, and so their joints (0x8E46E0), first
Entity::~Entity() = default;

Constraint& Entity::addConstraint(std::unique_ptr<Constraint> constraint) {
    Constraint& joint = *constraint;
    constraints_.push_back(std::move(constraint));

    if (joint.bodyB) linkConstraint(joint);
    if (world_ && joinsIslands(joint)) world_->constraintAdded(joint);

    return joint;
}

void Entity::removeConstraint(Constraint& constraint) {
    if (world_ && constraint.island) world_->constraintRemoved(constraint);
    if (constraint.bodyB) unlinkConstraint(constraint);

    for (size_t i = 0; i < constraints_.size(); i++) {
        if (constraints_[i].get() != &constraint) continue;

        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        return;
    }
}

void Entity::addBody(Body& body) {
    // 0x8E43B0
    body.proxy.entity = this;
    body.indexInEntity = u32(bodies_.size());
    body.proxy.flags = u8(localOnly_ ? body.proxy.flags | Proxy::LocalOnly : body.proxy.flags & ~Proxy::LocalOnly);
    bodies_.push_back(&body);
}

void Entity::removeBody(Body& body) {
    // 0x8E46E0: [I] the body's events in a world (3, and the entity listener's 1: 0x8916F0, the
    // body out of the world) aren't mirrored (docs/deviations.md T55 (3)): the engine takes its
    // entity out of the world first.
    // Its joints of this entity out of the islands (event 3) and freed, its links undone, the last
    // body into its slot
    if (std::find(bodies_.begin(), bodies_.end(), &body) == bodies_.end()) return;

    for (size_t i = 0; i < constraints_.size(); i++) {
        Constraint& joint = *constraints_[i];
        if (joint.bodyA != &body && joint.bodyB != &body) continue;

        if (world_ && joint.island) world_->constraintRemoved(joint);
        if (joint.bodyB) unlinkConstraint(joint);

        constraints_[i] = std::move(constraints_.back());
        constraints_.pop_back();
        i--;
    }

    while (!body.constraints.empty()) unlinkConstraint(*body.constraints.front());

    const u32 slot = body.indexInEntity;
    bodies_[slot] = bodies_.back();
    bodies_.pop_back();

    if (slot < bodies_.size()) bodies_[slot]->indexInEntity = slot;

    body.proxy.entity = nullptr;
    body.indexInEntity = kNoEntityIndex;
}

Matrix3 axisAngle(Vec3 axis, f32 angle) {
    const f32 half = angle * 0.5f;
    const f32 sine = LyN::CRuntime::libm_sse2_sinf(half);
    const f32 qx = axis.x * sine;
    const f32 qy = axis.y * sine;
    const f32 qz = axis.z * sine;
    const f32 w = LyN::CRuntime::libm_sse2_cosf(half);
    const f32 x2 = qx * 2.0f;
    const f32 y2 = qy * 2.0f;
    const f32 z2 = qz * 2.0f;
    const f32 wz = w * z2;
    const f32 wy = w * y2;
    const f32 wx = w * x2;
    const f32 yy = y2 * qy;
    const f32 xx = x2 * qx;
    const f32 zz = qz * z2;
    const f32 yz = z2 * qy;
    const f32 xy = y2 * qx;
    const f32 xz = z2 * qx;

    return {{{1.0f - (zz + yy), xy + wz, xz - wy},
             {xy - wz, 1.0f - (zz + xx), yz + wx},
             {xz + wy, yz - wx, 1.0f - (yy + xx)}}};
}

Matrix3 product(const Matrix3& left, const Matrix3& right) {
    Matrix3 out;

    for (int i = 0; i < 3; i++) {
        const Vec3& leftRow = left.row[i];
        out.row[i] = {(leftRow.x * right.row[0].x + leftRow.y * right.row[1].x) + leftRow.z * right.row[2].x,
                      (leftRow.x * right.row[0].y + leftRow.y * right.row[1].y) + leftRow.z * right.row[2].y,
                      (leftRow.x * right.row[0].z + leftRow.y * right.row[1].z) + leftRow.z * right.row[2].z};
    }

    return out;
}

Matrix3 invert(const Matrix3& matrix) {
    // The exe's names for the nine terms are a0, a1, a2, a4, a5, a6, a8, a9, a10 (the slots of the rows of four)
    const f32 m00 = matrix.row[0].x;
    const f32 m01 = matrix.row[0].y;
    const f32 m02 = matrix.row[0].z;
    const f32 m10 = matrix.row[1].x;
    const f32 m11 = matrix.row[1].y;
    const f32 m12 = matrix.row[1].z;
    const f32 m20 = matrix.row[2].x;
    const f32 m21 = matrix.row[2].y;
    const f32 m22 = matrix.row[2].z;

    const f32 c00 = m11 * m22 - m12 * m21;
    const f32 m02TimesM21 = m02 * m21;
    const f32 m01TimesM22 = m01 * m22;
    const f32 c02 = m01 * m12 - m02 * m11;
    const f32 determinant = (m00 * c00 - (m01TimesM22 - m02TimesM21) * m10) + m20 * c02;
    const f32 c01 = m02TimesM21 - m01TimesM22;
    const f32 c10 = m20 * m12 - m10 * m22;
    const f32 c11 = m00 * m22 - m20 * m02;
    const f32 c12 = m10 * m02 - m00 * m12;
    const f32 c20 = m10 * m21 - m20 * m11;
    const f32 c21 = m20 * m01 - m00 * m21;
    const f32 c22 = m00 * m11 - m10 * m01;

    if (!(kUnitDeterminantTolerance < std::fabs(determinant - 1.0f))) {
        return {{{c00, c01, c02}, {c10, c11, c12}, {c20, c21, c22}}};
    }

    const f32 inverseDeterminant = 1.0f / determinant;

    return {{{inverseDeterminant * c00, inverseDeterminant * c01, inverseDeterminant * c02},
             {inverseDeterminant * c10, inverseDeterminant * c11, inverseDeterminant * c12},
             {inverseDeterminant * c20, inverseDeterminant * c21, inverseDeterminant * c22}}};
}

V4 angleAbout(V4 axis, V4 target, V4 source) {
    const V4 axisCrossSource = cross4(axis, source);
    const f32 cosine = (target * source).hsumYXZ();
    const f32 sine = (target * axisCrossSource).hsumYXZ();

    return V4::splat(f32(LyN::CRuntime::libm_sse2_atan2(f64(sine), f64(cosine))));
}

Quaternion quaternionOf(const Matrix3& matrix) {
    const f32 m00 = matrix.row[0].x;
    const f32 m01 = matrix.row[0].y;
    const f32 m02 = matrix.row[0].z;
    const f32 m10 = matrix.row[1].x;
    const f32 m11 = matrix.row[1].y;
    const f32 m12 = matrix.row[1].z;
    const f32 m20 = matrix.row[2].x;
    const f32 m21 = matrix.row[2].y;
    const f32 m22 = matrix.row[2].z;
    const f32 xDifference = (m00 - m11) - m22;
    const f32 yDifference = (m11 - m00) - m22;
    const f32 zDifference = (m22 - m00) - m11;
    f32 largest = (m11 + m00) + m22;
    int largestIndex = 0;  // 0 the trace, 1 to 3 the x, y, z difference

    if (xDifference > largest) {
        largest = xDifference;
        largestIndex = 1;
    }

    if (yDifference > largest) {
        largest = yDifference;
        largestIndex = 2;
    }

    if (zDifference > largest) {
        largest = zDifference;
        largestIndex = 3;
    }

    const f32 root = std::sqrt(largest + 1.0f) * 0.5f;
    const f32 quarterOverRoot = 0.25f / root;
    Quaternion result;

    switch (largestIndex) {
        case 0:
            result = {(m12 - m21) * quarterOverRoot, (m20 - m02) * quarterOverRoot, (m01 - m10) * quarterOverRoot,
                      root};
            break;
        case 1:
            result = {root, (m10 + m01) * quarterOverRoot, (m20 + m02) * quarterOverRoot,
                      (m12 - m21) * quarterOverRoot};
            break;
        case 2:
            result = {(m10 + m01) * quarterOverRoot, root, (m21 + m12) * quarterOverRoot,
                      (m20 - m02) * quarterOverRoot};
            break;
        default:
            result = {(m20 + m02) * quarterOverRoot, (m21 + m12) * quarterOverRoot, root,
                      (m01 - m10) * quarterOverRoot};
            break;
    }

    return result;
}

}  // namespace LyN::MotionLibrary
