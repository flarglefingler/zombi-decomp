#pragma once

#include <memory>
#include <string>
#include <vector>

#include "MotionLibrary/Body.h"
#include "Gear/Types.h"
#include "MotionLibrary/Math.h"

// The motion library's rigid body, its entity and the scalar 3x3 rotation helpers.
// RigidBody is the dynamic body (mass, centre of mass, inertia, velocities, sleep timer, impulses, one integration
// step); Entity is the group of bodies and joints the pair filter and the queries' ignore lists name; the free
// functions at the end are the library's scalar 3x3 helpers (axis-angle rotation, product, inverse, the angle about
// an axis, the matrix's quaternion), which the integration and the joints use.
//
// Was: RigidBody.h (RigidBody), Entity.h (Entity), Rotation.h (the 3x3 helpers and Quaternion).
// Specified in docs/formats/motion_library.md 4, 6 and 8.2.

namespace LyN::MotionLibrary {

class Body;
class World;
struct Constraint;

// A rigid body (0x8801F0 -> 0x87EB50, vtable 0xCB24F0; docs/formats/motion_library.md 4, 6): the
// body with its mass (+0xC0, its inverse +0xC4), its centre of mass in the body's frame (+0xC8),
// its inertia about it (+0xE0, a 3x3 in rows of four) and the inverse (+0x110), its velocities
// (+0x140 linear, +0x14C angular), its damping and its sleep thresholds (+0x15C: the body's own,
// null for the world's).
class RigidBody final : public Body {
public:
    RigidBody();

    // vt+0x50 (0x87ED80): the shape added (0x8E56D0), the mass summed (0x87A360), then the centre
    // of mass (0x8EC9A0) and the inertia (0x8ECB10) unless keyframed (then +0x6E bit 4: they wait)
    u32 addShape(std::unique_ptr<Shape> shape, const Transform& local) override;
    void setKeyframed(bool on) override;

    // vt+0x58 (0x87F620): the base's, then with `update` the mass properties as keyframedMassProperties
    void setShapeTransform(u32 entry, const Transform& local, bool update) override;

    void keyframedMassProperties() override;
    void activate() override;    // 0x8EBB80
    void deactivate() override;  // 0x8EC160

    // 0x8EC3F0: the centre of mass moved by v·h, the rotation turned by ω·h about it (0x8E7FE0,
    // 0x8E8540) and re-orthonormalised (X, then Y less its X part, Z = X × Y, Y = Z × X), all in
    // scalar single precision (h is `dt`, the step)
    void integrate(f32 dt) override;

    // 0x8ED270: the still timer against the body's thresholds (−1: the world's): reset when the
    // body never sleeps or moves at least as fast as either; else it runs, and past the duration the
    // body is ready to sleep (state 1)
    void updateSleepTimer(f32 dt, f32 duration, f32 linearThreshold, f32 angularThreshold) override;

    // 0x8EC100: the volumetric entries' volumes summed
    f32 volume() const;

    // 0x880160 -> 0x8EC930: every volumetric entry's mass scaled by m / the old mass, the mass and
    // its inverse, the inertia (0x8ECB10); the body woken
    void setMass(f32 newMass);
    f32 mass() const { return mass_; }
    f32 inverseMass() const { return inverseMass_; }

    // 0x8EBEE0: an impulse through the centre of mass: v += j / m, unless keyframed (j is `impulse`)
    void applyLinearImpulse(Vec3 impulse);

    // 0x8EBCA0: an impulse `j` at the world point `p`, unless keyframed: v += j / m as 0x8EBEE0;
    // ω += (p − the centre of mass in the world) × j through the world's inverse inertia, Rᵀ·I⁻¹·R
    // (0x8E86F0, then 0x8E8540); j is `impulse`, p is `point`
    void applyImpulse(Vec3 impulse, Vec3 point);

    // +0xC8: the centre of mass in the body's frame; 0x880050 sets it alone
    Vec3 localCenterOfMass() const { return centerOfMass_; }
    void setLocalCenterOfMass(Vec3 centerOfMass);

    // 0x8EC9A0: the centre of mass from the volumetric shapes (the inertia isn't recomputed)
    void recomputeCenterOfMass() { updateCenter(); }

    // 0x87B210: a shape's density (its entry's mass = its volume × the density; the mass summed,
    // the centre of mass and the inertia unless keyframed); the body woken
    void setShapeDensity(u32 entry, f32 density);

    // The inertia about the centre of mass and its inverse (0x8ECB10, 0x8ED050), in the body's
    // frame, rows of three
    const Matrix3& inertia() const { return inertia_; }
    const Matrix3& inverseInertia() const { return inverseInertia_; }

    // 0x87FCB0 (the engine's vt+0x64, 0x7259C0): the inertia, its pending mass properties (+0x6E
    // bit 4: the centre, 0x8EC9A0, and the inertia, 0x8ECB10) made first
    const Matrix3& inertiaRead();

    Vec3 linearVelocity;   // +0x140
    Vec3 angularVelocity;  // +0x14C

    // The library's damping (0x724D90: 1 − 10^(−6·d) of the engine's), x, y, z linear and w angular
    // (docs/formats/motion_library.md 4.2) [I: its offset]
    f32 linearDamping[3] = {0, 0, 0};
    f32 angularDamping = 0;

    // +0x15C: the body's own sleep thresholds (linear velocity, angular velocity, still duration),
    // −1 for the world's; the exe keeps them behind a pointer, null for none
    f32 sleepThresholds[3] = {-1, -1, -1};

private:
    void sumMass();        // 0x87A360
    void updateCenter();   // 0x8EC9A0
    void updateInertia();  // 0x8ECB10 (then 0x8ED050)

    f32 mass_ = 0;                // +0xC0
    f32 inverseMass_ = 0;         // +0xC4
    Vec3 centerOfMass_;           // +0xC8
    Matrix3 inertia_{};           // +0xE0
    Matrix3 inverseInertia_{};    // +0x110
};

// A library entity (0x877D10 -> 0x8E4150, vtable 0xCB2984): a group of bodies, which the pair
// filter tells apart (two bodies of one entity also need their local groups and rules to pass,
// docs/formats/motion_library.md 8.2) and the queries' ignore lists name. The engine makes one per
// .mtn modifier (its physics entity, Motion/physics_entity.h).
class Entity {
public:
    explicit Entity(std::string name);
    ~Entity();
    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;

    const std::string& name() const { return name_; }

    // 0x8E43B0: the body joins (its index, its proxy's entity, the "local only" flag from +0x1E)
    void addBody(Body& body);
    void removeBody(Body& body);
    const std::vector<Body*>& bodies() const { return bodies_; }  // +0x20 / +0x24

    // 0x8E4420: a joint between two of its bodies joins its list (+0x3C) and its bodies' (with a
    // body B); in a world, into the islands (the listener's event 2, 0x8914F0) when its bodies are
    // enabled and A isn't keyframed or B moves and isn't
    Constraint& addConstraint(std::unique_ptr<Constraint> constraint);

    // 0x8E47E0: out of the islands (event 3) and the lists, freed
    void removeConstraint(Constraint& constraint);
    const std::vector<std::unique_ptr<Constraint>>& constraints() const { return constraints_; }
    World* world() const { return world_; }  // +0x10 while in a world

private:
    friend class World;
    std::string name_;
    std::vector<Body*> bodies_;
    std::vector<std::unique_ptr<Constraint>> constraints_;
    World* world_ = nullptr;

    // +0x1E bit 0: the bodies' "local only" flag (never set: docs/formats/motion_library.md 8.2)
    bool localOnly_ = false;
};

// The library's scalar 3x3 helpers.
// 0x8E7FE0: the rotation of `angle` about the unit `axis`, through the quaternion of the half angle
// (__libm_sse2_sinf and cosf): with x2 = 2·q.x etc., rows (1 − (zz + yy), xy + wz, xz − wy),
// (xy − wz, 1 − (zz + xx), yz + wx), (xz + wy, yz − wx, 1 − (yy + xx))
Matrix3 axisAngle(Vec3 axis, f32 angle);

// 0x8E8540: left × right, each term (l_i0·r_0j + l_i1·r_1j) + l_i2·r_2j (the exe's this × arg1 ×
// arg2 is out = arg2 × arg1)
Matrix3 product(const Matrix3& left, const Matrix3& right);

// 0x8E82F0: the inverse by cofactors; the determinant (a0·c00 − (a1·a10 − a2·a9)·a4) + a8·c02, the
// cofactors kept as they are when it's within 1e−6 of 1
Matrix3 invert(const Matrix3& matrix);

// 0x916D50: the angle from c to b about a, atan2(b·(a × c), b·c) (the dot products summed
// (y + x) + z, __libm_sse2_atan2 in double), splat (a is `axis`, b `target`, c `source`)
V4 angleAbout(V4 axis, V4 target, V4 source);

// A quaternion (x, y, z, w), the identity by default.
struct Quaternion {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// 0x8F3400: a rotation's quaternion (x, y, z, w) from its largest of the trace and the three
// diagonal differences: s = √(that + 1)·0.5 on its own component, the others the matching sums or
// differences of the off-diagonal terms × 0.25/s
Quaternion quaternionOf(const Matrix3& matrix);

}  // namespace LyN::MotionLibrary
