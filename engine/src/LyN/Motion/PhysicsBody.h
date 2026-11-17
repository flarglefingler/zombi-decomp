#pragma once

// PhysicsBody (header): the engine's body wrapper and the box query it makes of itself.
//   PhysicsBody   the engine's body (0x7237B0, 0x13C bytes, vtable 0xCA2038): the library body it owns, its .mtn
//                 body, its entity, shapes, flags, damping and the zones' sensibilities; the physics::Body the
//                 gamecode gets from an entity (vt+0x28). Contacts, overlaps, the three zone kinds and the move
//                 modes live on it
//   BodyBoxQuery  the body's box asked of the Main World or of one other body (0x723750), for the overlap-ignore
//                 pair (ignoreOverlappedBodies, enableWhenApart)
// Was: physics_body.h (PhysicsBody), body_box_query.h (BodyBoxQuery).
// Specified by docs/formats/motion.md 4.2 (the body), 4.3 (the keyframed drive), 4.7 (contacts), 4.8 (overlaps,
// zones).

#include <memory>
#include <vector>

#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "MotionLibrary/Body.h"
#include "Motion/ContactReports.h"
#include "Motion/PhysicsEntity.h"

namespace LyN::Motion {

class Joint;
class MotionBody;
class PhysicsBody;
class PhysicsEntity;

}  // namespace LyN::Motion

namespace LyN::MotionLibrary {
class RigidBody;
}  // namespace LyN::MotionLibrary

namespace LyN::Motion {

// A body wrapper (the engine's body, 0x7237B0, 0x13C bytes, vtable 0xCA2038; docs/formats/motion.md
// 4.2): the library body it owns, its .mtn body, its entity, its shapes, its flags and what the
// engine keeps beside the library (the damping as set, the zones' sensibilities). It is the
// physics::Body the gamecode gets from an entity (vt+0x28).
class PhysicsBody final : public physics::Body {
public:
    // 0x7237B0 (flags 0x803; the sensibilities 0.4, 0.4, 1, 1), bound to its library body
    PhysicsBody(std::unique_ptr<LyN::MotionLibrary::Body> library, PhysicsEntity& entity);
    ~PhysicsBody();
    PhysicsBody(const PhysicsBody&) = delete;
    PhysicsBody& operator=(const PhysicsBody&) = delete;

    LyN::MotionLibrary::Body& library() { return *library_; }
    const LyN::MotionLibrary::Body& library() const { return *library_; }
    LyN::MotionLibrary::RigidBody* rigid();  // null for a static body
    PhysicsEntity& entity() const { return entity_; }
    MotionBody* motionBody = nullptr;  // +4: its .mtn body (null for one made by the gamecode)

    // vt+8 (0x725990): the body's index in its entity
    u32 index() const;

    // vt+0xC (0x726450 -> 0x878B70): the library body isn't movable
    bool isStatic() const;

    // The shapes (vt+0x10 count, vt+0x14 shape i)
    std::vector<std::unique_ptr<PhysicsShape>>& shapes() { return shapes_; }

    // vt+0x20 / +0x28 (0x729610 -> 0x880100, 0x728F50 -> 0x87FFF0): a velocity, set unless the body
    // sleeps and `wake` is clear; with `wake` the body woken. Nothing on a static body
    void setLinearVelocity(Gear::Vec3 velocity, bool wake);
    void setAngularVelocity(Gear::Vec3 velocity, bool wake);
    Gear::Vec3 linearVelocity() const;   // vt+0x24 (0x725A50; zero for a static body)
    Gear::Vec3 angularVelocity() const;  // vt+0x2C (0x725540)

    // vt+0x40 / +0x44 (0x7296B0 -> 0x880160; 0x725B10): the mass (not on a static body)
    void setMass(f32 newMass);
    f32 mass() const;

    // vt+0x48 (0x729040): the mass density × 1000 × the volume
    void setDensity(f32 density);

    // vt+0x4C (0x7257D0): mass / (volume × 1000), 0.05 without a volume
    f32 density() const;

    // vt+0x50 (0x725F60 -> 0x8EC100): the volumetric shapes' volume (0 for a static body)
    f32 volume() const;

    // vt+0x54 (0x729650 -> 0x880050): the centre of mass in the body; vt+0x60 (0x728B60 ->
    // 0x87FFA0): computed from the shapes (0x8EC9A0)
    void setLocalCenterOfMass(Gear::Vec3 centre);
    void setAutomaticCenterOfMass();

    // vt+0x68 / +0x70 (0x729520 -> 0x729580, 0x728EC0): the damping as the .mtn gives it (+0x18..
    // +0x24), into the library as 1 − 10^(−6·clamp(d, 0, 1)) (0x724D90); in a floating zone only
    // kept (+0x9C, +0xA0) for when it leaves, the zone's applying meanwhile
    void setLinearDamping(f32 damping);
    void setAngularDamping(f32 damping);

    // 0x79C640: the linear damping per axis (+0x18, +0x1C, +0x20 and the library's), a floating
    // zone's horizontal and vertical
    void setLinearDampingAxes(f32 x, f32 y, f32 z);

    // vt+0x6C (0x725A10) / vt+0x74 (0x725500): the body's own, the kept one in a floating zone
    f32 linearDamping() const { return floatingZone ? savedLinearDamping : linearDamping_[0]; }
    f32 angularDamping() const { return floatingZone ? savedAngularDamping : angularDamping_; }

    // vt+0x78 / +0x7C (0x729CB0 -> 0x878CC0, 0x725F00): the world matrix (rows X, Y, Z, T; the
    // library body woken when its entity is in a world)
    void setMatrix(const Gear::Mat4& worldMatrix);
    Gear::Mat4 matrix() const;

    // 0x729C50: the teleport (the same, from a 3x4)
    void teleport(const Gear::Mat4& worldMatrix) { setMatrix(worldMatrix); }

    // 0x73F400: the library body's frame as a matrix (0x878A60, 0x79F4B0; [I] its rows' w lanes,
    // which nothing reading it uses, as matrix()'s)
    Gear::Mat4 physicsMatrix() const { return matrix(); }

    // vt+0x58 (0x725AB0 -> 0x87FC70): the centre of mass in the body (zero for a static one)
    Gear::Vec3 localCenterOfMass() const;

    // 0x7267B0: the keyframed drive toward `target` over `dt` (docs/formats/motion.md 4.3): at the
    // target (every row's x, y, z within 1e−4) the velocities above 1e−3 zeroed; else the
    // velocities that carry the centre of mass and the rotation there in `dt` (driveVelocities),
    // set and the body woken, or a teleport when |v| reaches maxLinear or |ω| maxAngular
    void driveTo(const Gear::Mat4& target, f32 dt, f32 maxLinear, f32 maxAngular);

    // The velocities of 0x7267B0, lane by lane as the exe forms them: 1/dt by rcpps and two Newton
    // steps; v = (target's centre − current centre)·(1/dt), each centre ((r0·c.x + t) + r1·c.y) +
    // r2·c.z; ω = 2·asin(q)·(1/dt) per lane, q = q_target ⊗ conj(q_current) (0xBB8780, the target's
    // negated when their dot isn't positive); also |v|² and |ω|² as x² + (y² + z²)
    struct Drive {
        Gear::Vec3 linearVelocity, angularVelocity;
        f32 linearSpeedSquared = 0, angularSpeedSquared = 0;
    };

    static Drive driveVelocities(const Gear::Mat4& current, const Gear::Mat4& target, Gear::Vec3 centre, f32 dt);

    // 0x7264D0: the mode-2 drive: the parent joint's motor toward `motorTarget` (the inverse of the
    // animation's local matrix): a hinge's target angle from it (0xB67030 between the base's
    // secondary axis and the attached one's through the matrix, about the base's axis; joint vt+0x24),
    // a spherical joint's target matrix (vt+0x18)
    void driveParentMotor(const Gear::Mat4& motorTarget);

    // vt+0x30 (0x7249B0): an impulse through the centre of mass, nothing on a static body: with
    // `shot` scaled as a shot's (shotImpulse), then the library's 0x87FB90: unless the body sleeps
    // and `wake` is clear, v += j / m (0x8EBEE0: not on a keyframed body); with `wake` the body
    // woken (0x890C60)
    void applyImpulse(Gear::Vec3 impulse, bool shot, bool wake);

    // vt+0x34 (0x724A30): an impulse `j` at the world point `p`, nothing on a static body: with
    // `shot` scaled as a shot's; then 0x87FC10: unless the body sleeps and `wake` is clear, the
    // library's 0x8EBCA0 (mot::RigidBody::applyImpulse); with `wake` the body woken (0x890C60).
    // Its fourth argument, the point's shot flag (0x724660: the point moved 60% of the way to the
    // centre of mass), is left out: the repulsive zones, its only caller here, pass 0
    void applyImpulseAt(Gear::Vec3 impulse, Gear::Vec3 point, bool shot, bool wake);

    // 0x724660(p, 0): the point moved 60% of the way to the world centre of mass (vt+0x5C
    // 0x725FB0: the local one, vt+0x58, through the world matrix, vt+0x7C, 0x48D030):
    // p × 0.39999998 + c × 0.6
    Gear::Vec3 shotPoint(Gear::Vec3 point) const;

    // 0x7247C0: a shot's impulse: × m / √((1·1 − m)·0.4 + m) (vt+0x44's mass), × the shoot
    // sensibility (+0x88), × its floating zone's factor (+0x98 → +0x118, 0.5: the constructor's,
    // which nothing sets) in one, else × 1
    Gear::Vec3 shotImpulse(Gear::Vec3 impulse) const;

    // vt+0x134 (0x7263E0): a repulsive zone (flag 0x100)
    bool repulsiveZone() const { return flags & kFlagRepulsiveZone; }

    // vt+0x98 (0x7262A0): one of its shapes detects collision (vt+0x14's vt+0x6C)
    bool collides() const;

    // vt+0x84 (0x725C20 -> 0x8789F0): the body's origin
    Gear::Vec3 position() const;

    // vt+0x80 (0x729950 -> 0x878C90): the origin (the library's vt+0x4C, 0x8E6CD0: the rotation
    // kept, the box), the body woken when its entity is in a world
    void setPosition(Gear::Vec3 newPosition);

    void setGravityDisabled(bool on);  // vt+0xB0 (0x7292F0 -> 0x878C60)
    void setCanSleep(bool on);         // vt+0xB8 (0x728E60 -> 0x878B90)
    bool canSleep() const;             // vt+0xBC

    // vt+0xC0 / +0xC8 / +0xD0 (0x729B50, 0x729AD0, 0x729BD0): the body's own sleep thresholds into
    // the library (0x8801B0, 0x880190, 0x8801D0; nothing on a static body); in a floating zone only
    // kept (+0xA4 .. +0xAC) for when it leaves, the zone's applying meanwhile
    void setSleepingLinearVelocity(f32 speed);
    void setSleepingAngularVelocity(f32 speed);
    void setSleepingStillDuration(f32 duration);

    // The library's threshold `i` (0x87FD90, 0x87FD50, 0x87FDC0: −1 without the body's own)
    f32 sleepingThreshold(u32 thresholdIndex) const;
    bool asleep() const;  // vt+0xD8 (0x726410: library state 2)

    // vt+0xDC / +0xE0 (0x729120, 0x7261B0): the enable (flag 1), written back into its .mtn body's
    // flag 0x40 (0x72A2A0), then 0x729D10: the library body enabled while flags 2, 1 and 0x800
    // (inserted) are all set, and the lists
    void setEnabled(bool on);
    bool enabled() const { return flags & kFlagEnabled; }

    // 0x752160: the inserted flag (0x800), then 0x729D10
    void setInserted(bool on);

    // 0x7403F0: the modifier/object apply gate (flag 2), separate from enable and insertion.
    void setApplied(bool on);

    // 0x729D10
    void updateActive();

    // vt+0xE4 (0x79BA40): the .mtn body flag 0x2 (contact analysis, read in updateLists)
    void setFlag4(bool on);
    void setContactReports(bool on);  // vt+0xEC (0x79B930): flag 8
    bool contactReports() const { return flags & kFlagContactReports; }  // vt+0xF0
    void setEffectorOnContact(bool on);                                  // 0x79B9B0: flag 0x10

    // vt+0xFC (0x729350 -> 0x880090): the keyframed switch; each shape's ragdoll group swapped
    // (0x79FD00, 0x7A0320), the lists; leaving it, the bodies it overlaps ignored (0x726080, [I]
    // with the queries); 0x72A700 then calls an empty function (0x627F00) for each shape
    void setKeyframed(bool on);
    bool keyframed() const;                      // vt+0x100 (0x7261E0 -> 0x87FE10)
    void setIgnoreOverlapOnUnkeyframe(bool on);  // 0x729A10: flag 0x2000 (the .mtn flag 0x800)
    void setFlag1000(bool on);                   // 0x728FF0: the library's +0x6E bit 6

    // +0x10: the joint to its parent (set on the joint's attached body when both are of one entity,
    // 0x72B030 / 0x72B2C0 / 0x72B1E0)
    Joint* parentJoint = nullptr;

    // 0x726230: a spherical parent joint with its motor on, or a hinge one in mode 1
    bool parentJointMotorised() const;

    // 0x729880: the move mode: 0 limp (keyframed off, the parent's motor off), 1 keyframed (motor
    // off), 2 powered (keyframed off, the parent's motor on); 0x725B60: 3 for a static body
    void setMoveMode(u32 mode);
    u32 moveMode() const;

    // 0x728FC0 -> 0x729810: the parent joint's motor on or off (a hinge's mode 1 / 0, a spherical
    // joint's switch); 0x728F90 -> 0x7297B0: its strength
    void setParentMotor(bool on);
    void setMotorsStrength(f32 strength);

    // 0x729E10(removing): the world's body lists (contact reports, overlaps, the zones)
    void updateLists(bool removing);

    // vt+0x88 (0x728BB0): every shape's collision group (0x79FE10, its rules from the table)
    void setGroup(u32 group, bool fromTable);

    // The contacts (docs/formats/motion.md 4.7). 0x799C50 (post-substep, for a body in the contact
    // reports' list whose entity is in a world): the library's contacts of the body (0x8789D0)
    // appended to this frame's (+0x2C)
    void gatherContacts();

    // 0x7995B0 (post-frame): the reports remade (+0x3C): one per other body, from its first
    // contact, unless either body's object is destroyed (+0x18 & 2); the contacts cleared (0x7991B0)
    void makeContactReports();

    // vt+0xF4 / +0xF8: this frame's reports
    size_t contactCount() const { return reports_.size(); }
    const ContactReport& contact(size_t index) const { return reports_[index]; }

    // The overlaps (a zone's, flag 0x40; docs/formats/motion.md 4.8). 0x799DB0 (post-substep, for
    // a body in the overlap reports' list): the library's overlaps of the body (0x878AB0) appended
    // to this frame's (+0x48), their count pushed (+0x58)
    void gatherOverlaps();

    // 0x799780 (post-frame): the reports remade (0x799370(0) clears +0x68 and +0x78): one per
    // gathered entry, unless an entry before its substep's had the same other body and state, nor
    // when either body's object is destroyed (+0x18 & 2); the entries and counts cleared. (The
    // list +0x78 it walks afterwards was cleared with the reports: nothing.)
    void makeOverlapReports();

    // +0x70 / 0x799110: this frame's reports
    size_t overlapCount() const { return overlapReports_.size(); }
    const OverlapReport& overlap(size_t index) const { return overlapReports_[index]; }

    // A repulsive zone's parameters (+0xC0..+0xE0; 0x73E8C0 sets them from the .mtn, the
    // constructor's defaults otherwise; docs/formats/motion.md 4.8)
    struct Repulsive {
        f32 strength = 30.0f;       // +0xC0 (vt+0x138, 0x729990)
        f32 rotationFactor = 0.2f;  // +0xC4 (vt+0x140, 0x729970)
        f32 centrifugal = 0.5f;     // +0xCC
        f32 movement = 0.5f;        // +0xD0
        u32 bones[4] = {};          // +0xD4..+0xE0: A0, A1, B0, B1, the skeleton's channels
    };

    Repulsive repulsive;

    // 0x79D7D0 (post-frame, the world's list +0x7C; Motion/PhysicsZones.cpp): each overlapping
    // body that moves pushed by the zone's velocity, then a skeleton-following capsule (flag 0x4000)
    // refitted to its bones
    void updateRepulsiveZone();

    // A door zone's strengths (+0xE4, +0xE8: the constructor's 1 and 3; 0x73E4E0 sets them from the
    // .mtn's door zone)
    struct Door {
        f32 rotationStrength = 1.0f;     // +0xE4
        f32 centrifugalStrength = 3.0f;  // +0xE8
    };

    Door door;

    // 0x79ECB0 (post-frame, the world's list +0x8C; Motion/PhysicsZones.cpp): each overlapping body
    // that moves, on the side the door turns toward, its velocity along the zone's Y set to the
    // arc the turn sweeps at its distance this frame and along X to the centrifugal strength
    void updateDoorZone(f32 dt);

    // --- The floating zones (water; Motion/PhysicsZones.cpp, docs/formats/motion.md 4.8) ---
    // A floating zone's parameters (+0xEC .. +0x118: the constructor's defaults; 0x73E630 sets
    // them from the .mtn's floating zone but the last)
    struct Floating {
        f32 density = 0.4f;                   // +0xEC (vt+0x110, 0x729230): × 1000 kg/m³
        f32 linearHorizontalDamping = 0.2f;   // +0xF0 (vt+0x118, 0x729250)
        f32 linearVerticalDamping = 0.4f;     // +0xF4 (vt+0x120, 0x729270)
        f32 angularDamping = 0.2f;            // +0xF8 (vt+0x128, 0x729210)
        f32 velocityUpMaxNorm = 0.4f;         // +0xFC: no buoyancy at or above this upward speed
        f32 sleepingLinearVelocity = 0.05f;   // +0x100
        f32 sleepingAngularVelocity = 0.05f;  // +0x104
        f32 sleepingStillDuration = 0.5f;     // +0x108
        f32 wavePeriod = 3.0f;                // +0x10C
        f32 waveHalfAmplitude = 0.02f;        // +0x110
        f32 waveSpeed = 1.0f;                 // +0x114
        f32 shotFactor = 0.5f;                // +0x118: a shot's impulse in it (0x7247C0)
    };

    Floating floating;

    // vt+0x10C (0x710B60): a floating zone (flag 0x400)
    bool isFloatingZone() const { return flags & kFlagFloatingZone; }

    // +0x98: the floating zone it's in (vt+0x130, 0x7257B0), null for none
    PhysicsBody* floatingZone = nullptr;

    // +0x9C, +0xA0, +0xA4 .. +0xAC: its own damping and sleep thresholds while in a zone (−1 out of one)
    f32 savedLinearDamping = -1, savedAngularDamping = -1;
    f32 savedSleeping[3] = {-1, -1, -1};

    // +0xB0: the buoyancy's point (its box's centre, lowered toward its submerged part), +0xBC
    // the submerged fraction (1 under the water line), both left by the last substep's buoyancy
    Gear::Vec3 buoyancyPoint;
    f32 submerged = 0;

    // 0x79C0F0: into `zone` (null: out of its zone): leaving one, its own damping and sleep
    // thresholds back; entering, kept and the zone's applied (flag 0x1000); then the lists
    void setFloatingZone(PhysicsBody* zone);

    // 0x79C010 (a zone's deactivation): the bodies its reports hold that are in it, out of it;
    // every ripple let go
    void releaseFloatingZone();

    // 0x79C6D0 (the pre-substep, the world's list +0xAC): the buoyancy of a body in a zone, for
    // the substep `h`
    void applyBuoyancy(f32 substepTime);

    // 0x79D6C0 (post-frame step 1, the world's list +0x9C): each deactivated body's ripples let go
    void floatingZoneExits();

    // 0x79D140 (post-frame step 8, the list +0x9C): a body entering gets the zone (its effects and
    // sound for body 0), one leaving loses it and its ripples; then each ripple follows its body
    void updateFloatingZone();

    // How many ripples the zone keeps (tools)
    size_t rippleCount() const { return ripples_.size(); }

    // 0x726490 (its entity leaving the world, 0x72E3F0): its overlaps' exits marked (0x799F00) and,
    // a floating zone, its bodies let go (0x79C010). [I] 0x726010(0) (which calls 0x72E290, on the
    // slots +0x94 and +0x118) isn't mirrored; it has nothing to do with the pairs of 0x726080
    void leaveWorld();

    // 0x726080 (from the keyframed switch, 0x729350, and from a shape's collision detection coming
    // on, 0x79FFB0): a body with the wrapper's flag 0x2000 (the .mtn's 0x800) asks the Main World
    // for the bodies its box overlaps (PhysicsBody.h, room for 20) and has its world keep every
    // other apart from it (PhysicsWorld::disablePair with the flag), until the post-frame's re-test
    // finds them apart
    void ignoreOverlappedBodies();

    // 0x72A600 (the post-frame's step 12, per recorded pair): its box against `other` only; with no
    // hit the pair is enabled again (PhysicsWorld::enablePair with the flag)
    void enableWhenApart(PhysicsBody& other);

    // 0x799F00 (its deactivation and destruction, before the library lets it go): a body that isn't
    // a zone has its overlaps gathered and its reports made now; each zone it overlaps marks its
    // reports of it state 3 (and gets one more on its list +0x78, which nothing reads)
    void markOverlapsExited();

    // The wrapper's flag bits (+0x14), and the default they start from (0x7237B0: 0x803).
    // 1 enabled, 2 (set at the creation), 4 (vt+0xE4), 8 contact reports, 0x10 effector on
    // contact, 0x40 overlaps, 0x100 repulsive zone, 0x200 repulsive all round, 0x400 floating zone,
    // 0x800 inserted, 0x2000 the .mtn flag 0x800, 0x4000 a capsule following the skeleton, 0x8000
    // door zone
    static constexpr u32 kFlagEnabled = 0x1;
    // the apply gate (0x7403F0), set at the creation
    static constexpr u32 kFlagApplied = 0x2;
    // vt+0xE4 (0x79BA40)
    static constexpr u32 kFlagContactAnalysis = 0x4;
    // vt+0xEC (0x79B930)
    static constexpr u32 kFlagContactReports = 0x8;
    // 0x79B9B0
    static constexpr u32 kFlagEffectorOnContact = 0x10;
    // a zone's overlap reports
    static constexpr u32 kFlagOverlaps = 0x40;
    // vt+0x134 (0x7263E0)
    static constexpr u32 kFlagRepulsiveZone = 0x100;
    static constexpr u32 kFlagRepulsiveAllRound = 0x200;
    // vt+0x10C (0x710B60)
    static constexpr u32 kFlagFloatingZone = 0x400;
    // 0x752160
    static constexpr u32 kFlagInserted = 0x800;
    // the .mtn flag 0x800 (0x729A10)
    static constexpr u32 kFlagIgnoreOverlapOnUnkeyframe = 0x2000;
    // a capsule following the skeleton
    static constexpr u32 kFlagSkeletonCapsule = 0x4000;
    static constexpr u32 kFlagDoorZone = 0x8000;
    // 0x803
    static constexpr u32 kFlagsAtCreation = kFlagEnabled | kFlagApplied | kFlagInserted;

    u32 flags = kFlagsAtCreation;

    // +0x88 .. +0x94: the shoot, floating, repulsive and door zones' sensibilities
    f32 shootSensibility = 0.4f, floatingSensibility = 0.4f, repulsiveSensibility = 1, doorSensibility = 1;

    // --- physics::Body ---
    bool staticIs() const override { return isStatic(); }  // vt+0xC
    void boxGet(Gear::Vec3 minMax[2]) const override;      // vt+0x1C (0x725480 -> 0x8789A0)

    // vt+0x20
    void linearVelocitySet(const Gear::Vec3* velocity, bool wake) override { setLinearVelocity(*velocity, wake); }
    void linearVelocityGet(Gear::Vec3* out) const override { *out = linearVelocity(); }  // vt+0x24
    void angularVelocitySet(const Gear::Vec3* velocity, bool wake) override {  // vt+0x28
        setAngularVelocity(*velocity, wake);
    }

    void angularVelocityGet(Gear::Vec3* out) const override { *out = angularVelocity(); }  // vt+0x2C
    void linearDampingSet(f32 damping) override { setLinearDamping(damping); }              // vt+0x68
    void angularDampingSet(f32 damping) override { setAngularDamping(damping); }            // vt+0x70
    u32 contactCountGet() const override { return u32(contactCount()); }                    // vt+0xF4
    const physics::Contact* contactGet(u32 index) const override {
        return index < reports_.size() ? &reports_[index] : nullptr;
    }  // vt+0xF8

    void queryFlagsSet(u64 flags) override;
    void collisionSet(bool on) override;  // vt+0xAC (0x728D40): each shape's vt+0x68
    void positionGet(Gear::Vec3* out) const override { *out = position(); }  // vt+0x84
    void worldCenterOfMassGet(Gear::Vec3* out) const override;
    void localCenterOfMassGet(Gear::Vec3* out) const override { *out = localCenterOfMass(); }
    void matrixGet(Gear::Mat4* out) const override { *out = matrix(); }  // vt+0x7C

    // vt+0x30
    void impulseApply(const Gear::Vec3* impulse, bool shot, bool wake) override { applyImpulse(*impulse, shot, wake); }
    void impulseApplyAt(const Gear::Vec3* impulse, const Gear::Vec3* point, bool shot, bool pointShot,
                        bool wake) override {
        applyImpulseAt(*impulse, pointShot ? shotPoint(*point) : *point, shot, wake);  // vt+0x34
    }

    void matrixSet(const Gear::Mat4* worldMatrix) override { setMatrix(*worldMatrix); }  // vt+0x78
    void sleepingLinearVelocitySet(f32 speed) override { setSleepingLinearVelocity(speed); }          // vt+0xC0
    void sleepingAngularVelocitySet(f32 speed) override { setSleepingAngularVelocity(speed); }        // vt+0xC8
    void sleepingStillDurationSet(f32 duration) override { setSleepingStillDuration(duration); }      // vt+0xD0
    bool isAsleep() const override { return asleep(); }                        // vt+0xD8
    void enableSet(bool on) override { setEnabled(on); }                       // vt+0xDC
    bool isEnabled() const override { return enabled(); }                      // vt+0xE0
    bool isRepulsiveZone() const override { return repulsiveZone(); }          // vt+0x134
    u32 moveModeGet() const override { return moveMode(); }                    // vt+0x14C
    physics::Body* floatingZoneGet() const override { return floatingZone; }  // vt+0x130

private:
    // A ripple a zone keeps on a body in it (8 bytes, 0x723C00: the body, the effect's reference)
    struct Ripple {
        PhysicsBody* body = nullptr;
        OBJRef* effect = nullptr;
    };

    void spawnFloatingEffect(u32 effectKind, PhysicsBody& body, Gear::Vec3 position, f32 scale);  // 0x79BC20
    void playFloatingSound(u32 effectKind, PhysicsBody& body, f32 parameter);                     // 0x79BB30
    void stopRipples(const PhysicsBody* body);  // 0x79BD50 (null: every one)
    void removeRipple(size_t rippleIndex);      // 0x79BDD0
    std::vector<Ripple> ripples_;               // +0x11C
    std::unique_ptr<LyN::MotionLibrary::Body> library_;  // +0xC
    PhysicsEntity& entity_;                              // +8
    std::vector<std::unique_ptr<PhysicsShape>> shapes_;
    f32 linearDamping_[3] = {0, 0, 0};  // +0x18
    f32 angularDamping_ = 0;            // +0x24
    std::vector<LyN::MotionLibrary::BodyContact> contacts_;  // +0x2C: this frame's library contacts
    std::vector<ContactReport> reports_;                     // +0x3C
    std::vector<LyN::MotionLibrary::BodyOverlap> overlaps_;  // +0x48: this frame's library overlaps
    std::vector<u32> overlapCounts_;                         // +0x58: each substep's count
    std::vector<OverlapReport> overlapReports_;              // +0x68
};

// The box query the engine makes of a body (0x723750, 0x1C bytes of state: the box shape, the query
// params and the result; docs/formats/motion.md 4.2): the body's box through physics::Interface
// (the box shape vt+0xEC, the params vt+0xF4), asked of the world (vt+0xB4, 0x7282A0) or of one other
// body (vt+0xB0, 0x728360), its result read back by index (0x725C80). It's what a body that switches
// its collision on or leaves keyframed asks of the bodies it overlaps (0x726080,
// PhysicsBody::ignoreOverlappedBodies) and what the disabled pairs' re-test asks (0x72A600,
// PhysicsBody::enableWhenApart).
class BodyBoxQuery {
public:
    // 0x723750: the params and the box shape made. Without the manager's queries, no query runs
    BodyBoxQuery();

    // 0x723C50: the result, params and box released (0x723CD0 frees the body list of 0x728360)
    ~BodyBoxQuery();
    BodyBoxQuery(const BodyBoxQuery&) = delete;
    BodyBoxQuery& operator=(const BodyBoxQuery&) = delete;

    bool valid() const { return box_ != nullptr; }

    // 0x724BB0: `body`'s box (vt+0x1C) as a box of its middle and half extents, axes the world's;
    // the params' query mask 0x1000, and 0x20000 as well when one of the body's shapes is in group
    // 12 or 1
    void setBox(PhysicsBody& body);

    // 0x7282A0(context, maxHits, world 0): the box against the Main World's bodies (vt+0xB4); a result
    // from an earlier query is released first
    void queryWorld(i32 context, i32 maxHits);

    // 0x728360(context, maxHits, {other}): against `other` only (vt+0xB0)
    void queryBody(i32 context, i32 maxHits, PhysicsBody& other);

    // vt+0xFC: the context's queued queries run, their results filled
    void run(i32 context);

    // The result's vt+0x10 (false without a result: 0x72A67D)
    bool hit() const;

    // 0x725C80: the result's count (vt+0x14), and hit `i`'s body (the hit's +8)
    u32 hitCount() const;
    PhysicsBody* hitBody(u32 hitIndex) const;

private:
    physics::Interface* queries_ = nullptr;
    physics::Box* box_ = nullptr;             // +0
    physics::QueryParams* params_ = nullptr;  // +4
    physics::Result* result_ = nullptr;       // +8
};

}  // namespace LyN::Motion
