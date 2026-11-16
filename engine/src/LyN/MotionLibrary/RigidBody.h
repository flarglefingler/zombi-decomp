#pragma once

#include "MotionLibrary/body.h"

// A rigid body (0x8801F0 -> 0x87EB50, vtable 0xCB24F0; docs/formats/motion_library.md 4, 6): the
// body with its mass (+0xC0, its inverse +0xC4), its centre of mass in the body's frame (+0xC8),
// its inertia about it (+0xE0, a 3x3 in rows of four) and the inverse (+0x110), its velocities
// (+0x140 linear, +0x14C angular), its damping and its sleep thresholds (+0x15C: the body's own,
// null for the world's).
namespace LyN::MotionLibrary {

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
    // scalar single precision
    void integrate(f32 h) override;

    // 0x8ED270: the still timer against the body's thresholds (−1: the world's): reset when the
    // body never sleeps or moves at least as fast as either; else it runs, and past the duration the
    // body is ready to sleep (state 1)
    void updateSleepTimer(f32 h, f32 duration, f32 linear, f32 angular) override;

    // 0x8EC100: the volumetric entries' volumes summed
    f32 volume() const;

    // 0x880160 -> 0x8EC930: every volumetric entry's mass scaled by m / the old mass, the mass and
    // its inverse, the inertia (0x8ECB10); the body woken
    void setMass(f32 m);
    f32 mass() const { return mass_; }
    f32 inverseMass() const { return inverseMass_; }

    // 0x8EBEE0: an impulse through the centre of mass: v += j / m, unless keyframed
    void applyLinearImpulse(Vec3 j);

    // 0x8EBCA0: an impulse `j` at the world point `p`, unless keyframed: v += j / m as 0x8EBEE0;
    // ω += (p − the centre of mass in the world) × j through the world's inverse inertia, Rᵀ·I⁻¹·R
    // (0x8E86F0, then 0x8E8540)
    void applyImpulse(Vec3 j, Vec3 p);

    // +0xC8: the centre of mass in the body's frame; 0x880050 sets it alone
    Vec3 localCenterOfMass() const { return com_; }
    void setLocalCenterOfMass(Vec3 c);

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
    void sumMass();          // 0x87A360
    void updateCenter();     // 0x8EC9A0
    void updateInertia();    // 0x8ECB10 (then 0x8ED050)
    f32 mass_ = 0, inverseMass_ = 0;  // +0xC0, +0xC4
    Vec3 com_;                        // +0xC8
    Matrix3 inertia_{}, inverseInertia_{};  // +0xE0, +0x110
};

}  // namespace LyN::MotionLibrary
