#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// physics::Interface: the physics library's queries, as the DLL asks the registry for them under
// that name (global 0x1039A0B8; the exe's object is 0x63FB60, vtable 0xC94840). Only what the
// gamecode uses is here: the rays the puppet's ground snap (Steering, 0x10282250) and the
// GMatManager's ground ray (the footsteps' and landing's surface, 0x102A9050) cast, which go: a
// ray (vt+0xBC) set to the segment (ray vt+8), query params (vt+0xF4, the default mask 0x52801)
// that ignore the puppet's own bodies (params vt+0xC), world 0 (vt+0x1C), both committed (ray
// vt+0x10, params vt+8), the cast (vt+0x84, context 0, one hit), the context's queries run
// (vt+0xFC), then the result read (vt+0x14 count, vt+0x18 hit: its position, normal, surface
// and object) and everything released (vt+0xB8, +0xF8, +0xC0).
// Research: docs/formats/physics.md. zd_ names: the methods' own aren't known.
namespace physics {

// A physics world (vt+0x1C: 0 "Physics Main World", 1 "Physics Zde World").
struct zd_World;

// A ray query's shape (vtable 0xC94984).
class zd_Ray {
public:
    // vt+8 (0x645E00): from `origin` along `delta` (its length is the ray's).
    virtual void zd_Set(const core::Vec3* origin, const core::Vec3* delta) = 0;

    // vt+0x10: committed into the library's descriptor before the cast.
    virtual void zd_Commit() = 0;

    // [I] The DLL reads the ray's +0x1C directly (the paired action's placement, 0x101061E0; the
    // finishing blow's sweeps, 0x100FF360): its
    // length, which vt+8 sets to the square root of the delta's squared length (0x478EA0); this is
    // that read.
    virtual f32 zd_LengthGet() const = 0;

protected:
    ~zd_Ray() = default;
};

// A sphere sweep's shape (made by vt+0xC4, released by vt+0xC8).
class zd_SphereSweep {
public:
    // vt+8 (0x645F20): a sphere of `radius` from `origin` along `delta` (kept as a unit direction
    // and a length).
    virtual void zd_Set(f32 radius, const core::Vec3* origin, const core::Vec3* delta) = 0;

    // vt+0x10: committed into the library's descriptor before the cast.
    virtual void zd_Commit() = 0;

protected:
    ~zd_SphereSweep() = default;
};

// A stationary sphere (vt+0xDC / +0xE0, vtable 0xC949E4).
class zd_Sphere {
public:
    virtual void zd_Set(const core::Vec3* centre, f32 radius) = 0;  // 0x646060
    virtual void zd_Commit() = 0;                                // 0x7340A0

protected:
    ~zd_Sphere() = default;
};

// A stationary box (vt+0xEC / +0xF0, vtable 0xC94A0C): an axis-aligned or turned box for the overlap
// queries (vt+0xB4 against a world, vt+0xB0 against some bodies).
class zd_Box {
public:
    // vt+8 (0x645BE0): the box's frame as a matrix (rows X, Y, Z, T, copied whole, 0x476350) and its
    // half extents (+0x44 of the wrapper)
    virtual void zd_Set(const core::Mat4* frame, const core::Vec3* halfExtents) = 0;

    // vt+0xC (0x733EC0): committed into the library's descriptor (the matrix without its w lanes,
    // 0x79FA10, and the half extents) before the query
    virtual void zd_Commit() = 0;

protected:
    ~zd_Box() = default;
};

// A capsule sweep's shape (vtable 0xC949B4, made by vt+0xCC, released by vt+0xD0): the cricket
// bat's and the push's hit tests (docs/gameplay/melee.md 4.2, 4.3).
class zd_CapsuleSweep {
public:
    // vt+0xC: a capsule of `radius` round the segment through `centre` along `axis` (± halfLength),
    // swept along the unit `direction` over `length`. [V] The order of the setter's arguments is the
    // callers' (0x10066970, 0x100676F0): 0x645D20 keeps them as axis, radius, half-length, centre, direction,
    // length, and 0x733F00 / 0x732260 copy them into the library's descriptor with the half-length and
    // the radius swapped in place; the library's sweep (0x87D810) scales the axis by the descriptor's
    // first number (the half-length) and adds the second (the radius) to each half-extent
    virtual void zd_Set(const core::Vec3* axis, f32 radius, f32 halfLength, const core::Vec3* centre,
                        const core::Vec3* direction, f32 length) = 0;

    // vt+0x10: committed into the library's descriptor before the cast.
    virtual void zd_Commit() = 0;

protected:
    ~zd_CapsuleSweep() = default;
};

// A query's filter (vtable 0xC94A20; default query mask 0x52801).
class zd_QueryParams {
public:
    // vt+8 (0x733D30): builds the library filter before the cast.
    virtual void zd_Commit() = 0;

    // vt+0xC (0x732740): ignores the object's bodies (its class-0x44 modifiers).
    virtual void zd_IgnoreObject(zd_OBJ* object) = 0;

    // [I] The DLL writes the query mask's two dwords at +0x10 / +0x14 directly (the interaction
    // manager's line of sight: 1, 0; the crouch's headroom sweep: 2, 0); this is that write.
    virtual void zd_QueryMaskSet(u32 low, u32 high) = 0;

    // [I] The all-mask's two dwords at +0x18 / +0x1C, which the DLL writes directly too (the player
    // camera's sphere cast, 0x101945F0: 0x30000, 0): an entry answers only with all of its bits
    virtual void zd_QueryAllMaskSet(u32 low, u32 high) = 0;

    // vt+4 (0x647690): back to the defaults (flags 0, the mask 0x52801, the all-mask 0, the
    // materials' masks −1 / 0, no object ignored), then committed (vt+8)
    virtual void zd_Reset() = 0;

    // [I] The engine's sound propagation ORs flags into +0x08 directly (0x5CF8B4: 0x80, the mesh
    // triangles' back faces too; docs/formats/motion_library.md 9.1); this is that write. The DLL
    // never sets them.
    virtual void zd_QueryFlagsAdd(u32 flags) = 0;

protected:
    ~zd_QueryParams() = default;
};

class zd_Body;

// A cast hit (0x38 bytes in the original, filled by 0x7348A0: +4 the entity, +8 the body wrapper,
// +0xC the shape wrapper, +0x10 the shape's index, +0x14 the triangle, +0x1C the position, +0x28
// the normal, +0x34 the distance; docs/formats/motion_library.md 9.4).
class zd_CastHit {
public:
    // vt+0xC (0x7347D0 -> 0x645540): the surface's sound id, a value of the Material switch
    // variable: on a triangle mesh the material of the triangle's .geo element in the body's MOTION
    // component's .mat (its .mta +0x20), on another shape the shape's own (+0x14); 0 without one.
    virtual u32 zd_MaterialGet() const = 0;

    // vt+0x10 (0x7346F0 -> 0x645210): the surface's game material id (an index into the game
    // materials' manager's lists, Mng_GMat): on a triangle mesh the triangle's layer-0 id in its
    // .geo's per-triangle game materials (+0x8C, 0x645280; 0 without them), on another shape the
    // shape's own (+0x10).
    virtual u32 zd_GameMaterialGet() const = 0;

    // vt+0x14: the object whose body was hit (body vt+4 -> the modifier's +0x20).
    virtual zd_OBJ* zd_ObjectGet() const = 0;

    // The hit body's kind (the entity, +4, its vt+0xC, 0x72DE40 -> 0x7510C0: its MTN modifier's
    // rank among its object's; a byte, bits 1-2 of a hit record's flags) and part (the body
    // wrapper, +8, its vt+8, 0x725990: its index in its entity; the record's body part from bit
    // 3); and the hit's +8 itself (the body wrapper), which the gamecode tells hits apart by
    // (0x10066FC7)
    virtual u8 zd_BodyKindGet() const = 0;
    virtual u8 zd_ShapePartGet() const = 0;
    virtual const void* zd_ShapeGet() const = 0;

    // The hit's body (+8, a body wrapper): static (its vt+0xC, 0x726450) and keyframed (vt+0x100,
    // 0x7261E0) (a zone effect's ground snap and line of sight, 0x10040E50, 0x10041610)
    virtual bool zd_BodyStaticGet() const = 0;
    virtual bool zd_BodyKeyframedGet() const = 0;

    // [I] The DLL reads the hit's +8 directly (the melee sweeps' impulses on a wall's body,
    // 0x100675AC, 0x100681D3); this is that read: the body wrapper, null for none
    virtual zd_Body* zd_BodyGet() const = 0;

    core::Vec3 position;  // +0x1C
    core::Vec3 normal;    // +0x28
    f32 distance = 0;     // +0x34: how far along the cast the hit is (m; the gamecode adds it times the
                          // sweep's unit direction to its origin)

protected:
    ~zd_CastHit() = default;
};

// A cast's result (vtable 0xCA23D8), filled when its context's queries run.
class zd_Result {
public:
    // vt+0x10: the cast hit something. [I] A cast with room for no hit (maxHits 0, the zombies'
    // lines of sight) answers only this.
    virtual bool zd_HasHit() const = 0;
    virtual i32 zd_CountGet() const = 0;              // vt+0x14
    virtual const zd_CastHit* zd_HitGet(i32 i) const = 0;  // vt+0x18

protected:
    ~zd_Result() = default;
};

// A body's contact with another body this frame (the engine's contact report, 0x7C bytes, vtable
// 0xCA2274; docs/formats/motion.md 4.7).
class zd_Contact {
public:
    // vt+0x28 (0x7A0890): the other body's object (its entity's owner, the MTN modifier's object;
    // the spitter's projectile takes what it touched, 0x100498B0)
    virtual zd_OBJ* zd_OtherObjectGet() const = 0;

protected:
    ~zd_Contact() = default;
};

// A MOTION body (a rigid body of a .mtn entity; the body wrapper, vtable 0xCA2038).
class zd_Body {
public:
    // vt+0xC (0x726450 -> 0x878B70): the library body isn't movable (a static body)
    virtual bool zd_StaticIs() const = 0;

    // vt+0x1C (0x725480 -> 0x8789A0): the body's box (its proxy's: min, then max)
    virtual void zd_BoxGet(core::Vec3 minMax[2]) const = 0;

    // vt+0x20 / +0x28 (0x729610, 0x728F50): the linear and angular velocity, set unless the body
    // sleeps and `wake` is clear, the body woken with `wake`; vt+0x24 (0x725A50): the linear one
    virtual void zd_LinearVelocitySet(const core::Vec3* v, bool wake) = 0;
    virtual void zd_LinearVelocityGet(core::Vec3* out) const = 0;
    virtual void zd_AngularVelocitySet(const core::Vec3* w, bool wake) = 0;
    virtual void zd_AngularVelocityGet(core::Vec3* out) const = 0;  // vt+0x2C (0x725540)

    // vt+0x68 / +0x70 (0x729520, 0x728EC0): the damping as a .mtn gives it
    virtual void zd_LinearDampingSet(f32 d) = 0;
    virtual void zd_AngularDampingSet(f32 d) = 0;

    // vt+0xF4 / +0xF8: this frame's contact reports (a body whose .mtn flag 0x80 asks for them)
    virtual u32 zd_ContactCountGet() const = 0;
    virtual const zd_Contact* zd_ContactGet(u32 i) const = 0;

    // vt+0xAC (0x728D40): every shape's collision on or off (each shape's vt+0x68)
    virtual void zd_CollisionSet(bool on) = 0;
    virtual void zd_QueryFlagsSet(u64 flags) = 0; // vt+0xA0, 0x728DA0: each shape vt+0x58

    // vt+0x84: the body's position (the weapons' paf records read their hit body parts' with it,
    // 0x1025C0A0)
    virtual void zd_PositionGet(core::Vec3* out) const = 0;

    // vt+0x5C (0x725FB0): local centre of mass through the body's world matrix.
    virtual void zd_WorldCenterOfMassGet(core::Vec3* out) const = 0;

    // vt+0x58 (0x725AB0): local centre of mass, zero on a static body.
    virtual void zd_LocalCenterOfMassGet(core::Vec3* out) const = 0;

    // vt+0x7C: the body's world matrix (rows X, Y, Z, T; the zombie's lying pick reads its body 5's
    // rows, 0x10276320)
    virtual void zd_MatrixGet(core::Mat4* out) const = 0;

    // vt+0x30 (0x7249B0): an impulse through the centre of mass (nothing on a static body); with
    // `shot` scaled first as a shot's (0x7247C0: by m / √((1 − m)·0.4 + m), the shoot sensibility
    // and a floating zone's factor); with `wake` the body woken (behaviour 9's paf impulse,
    // 0x10261440)
    virtual void zd_ImpulseApply(const core::Vec3* impulse, bool shot, bool wake) = 0;

    // vt+0x34 (0x724A30): an impulse at the world point `point` (nothing on a static body), `shot`
    // scaled as a shot's (0x7247C0), with `pointShot` the point moved 60% of the way to the world
    // centre of mass first (0x724660(point, 0): × 0.4 + × 0.6), `wake` waking the body (the
    // armored zombie's thrown helmet, 0x1008CA20)
    virtual void zd_ImpulseApplyAt(const core::Vec3* impulse, const core::Vec3* point, bool shot, bool pointShot,
                                   bool wake) = 0;

    // vt+0x78 (0x729CB0): the body's world matrix set (rows X, Y, Z, T; 0x79FA10, 0x878CC0)
    virtual void zd_MatrixSet(const core::Mat4* m) = 0;

    // vt+0xC0 / +0xC8 / +0xD0 (0x729B50, 0x729AD0, 0x729BD0): the body's own sleep thresholds
    // (linear and angular velocity, still duration; the hung zombie's 0.3, 0.3, 0.4, 0x100994A0)
    virtual void zd_SleepingLinearVelocitySet(f32 v) = 0;
    virtual void zd_SleepingAngularVelocitySet(f32 v) = 0;
    virtual void zd_SleepingStillDurationSet(f32 t) = 0;

    // vt+0xD8 (0x726410): asleep
    virtual bool zd_IsAsleep() const = 0;

    // vt+0xDC (0x729120) / vt+0xE0 (0x7261B0): enabled (CUT switches the lost part's off,
    // 0x102663C0; the puppet the repulsive zones, 0x10276F90)
    virtual void zd_EnableSet(bool on) = 0;
    virtual bool zd_IsEnabled() const = 0;

    // vt+0x134 (0x7263E0): a repulsive zone (flag 0x100)
    virtual bool zd_IsRepulsiveZone() const = 0;

    // vt+0x14C (0x725B60): the move mode: 0 limp, 1 keyframed, 2 powered, 3 static
    virtual u32 zd_MoveModeGet() const = 0;

    // vt+0x130 (0x7257B0): the floating zone (water) the body is in (+0x98), null for none: the
    // projectiles' water test (0x10044CC0, the flare's and molotov's, 0x100498B0). docs/formats/
    // motion.md 4.8
    virtual zd_Body* zd_FloatingZoneGet() const = 0;

protected:
    ~zd_Body() = default;
};

// A MOTION component's entity: its bodies (the doors switch theirs, docs/gpe/doors.md 8.3).
class zd_Entity {
public:
    virtual u32 zd_BodyCountGet() const = 0;  // vt+0x24
    virtual zd_Body* zd_BodyGet(u32 i) = 0;   // vt+0x28

    // vt+0x40 (0x72CD10 -> the MTN modifier's 0x7508E0): every body placed on its target (0x740350)
    // and its velocities zeroed: the teleport a placed object's bodies follow it with
    virtual void zd_ResetBodiesToTargets() = 0;

    // vt+0x48: an effector command of the ragdoll (the .mtn's effector configurations, ids 50-62:
    // the puppet's 0x10276080, the event 0xE path to 0x7A0DA0) with a value (its evolution's time)
    virtual void zd_Command(i32 command, f32 value) = 0;

    // vt+0x50 (0x72DF80): the contact analysis on (m_contactAnalyze, +0x18)
    virtual bool zd_ContactAnalyzeGet() const = 0;

    // vt+0x7C (0x72DE20): the contact analysis's state bits (+0xD8: 1 / 2 no contact, 4 / 8 a
    // contact, 0x10 / 0x20 not moving, 0x40 / 0x80 moving, 0x100 an impact; the zombie's rest test
    // reads 0x30, 0x1008D780)
    virtual u32 zd_ContactStateGet() const = 0;

    // [I] Host accessor for entity vt+0x80 (0x72DD50)'s ContactReport +0x6C.
    // The DLL reads this normal directly (0x1026AE00); T203 records the layout bridge.
    virtual void zd_ContactNormalGet(core::Vec3* out) const = 0;

protected:
    ~zd_Entity() = default;
};

// A joint the gamecode made (the engine's joint wrapper, 0x72AB70, vtable 0xCA2198): the hung
// zombie's rope (0x100994A0).
class zd_Joint {
protected:
    ~zd_Joint() = default;
};

class Interface {
public:
    virtual zd_World* zd_WorldGet(i32 index) = 0;  // vt+0x1C (0x645820)

    // vt+0x2C (0x645300): a MOTION modifier's (component class 0x44) entity, null without one
    virtual zd_Entity* zd_EntityGet(zd_MDF* motion) = 0;

    // vt+0x5C (0x643C40 -> 0x72B1E0): a point-to-point joint named `name` from body `a` (anchored
    // at `anchorA` in it) to body `b` (at `anchorB`), the library's (0x87C3A0) in the world (or in
    // the entity when both are of one, then `b`'s parent joint)
    virtual zd_Joint* zd_PointToPointCreate(const char* name, zd_Body* a, zd_Body* b, const core::Vec3* anchorA,
                                            const core::Vec3* anchorB) = 0;

    // vt+0x70 (0x6445E0 -> 0x72B540): the joint wrapper deleted (its destructor, 0x72AC10, doesn't
    // touch the library's joint)
    virtual void zd_JointRelease(zd_Joint* joint) = 0;

    // vt+0x84 (0x644330 -> 0x7336A0): a ray against a world, queued in query context `context`
    // with room for `maxHits` hits, nearest first (the pistol's bullet asks for 3, 0x100576E0).
    virtual zd_Result* zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits,
                                       zd_QueryParams* params) = 0;

    // vt+0x8C: a sphere sweep against a world, queued like the rays (the crouch's headroom test).
    virtual zd_Result* zd_CastSphereSweepWorld(i32 context, zd_World* world, zd_SphereSweep* sweep, i32 maxHits,
                                               zd_QueryParams* params) = 0;

    // vt+0x94 (0x7331B0): a capsule sweep against a world, queued like the rays (the melee hit tests).
    virtual zd_Result* zd_CastCapsuleSweepWorld(i32 context, zd_World* world, zd_CapsuleSweep* sweep, i32 maxHits,
                                                zd_QueryParams* params) = 0;

    // vt+0xA4 (0x644430 -> 0x733C00): stationary overlaps, discovery order.
    virtual zd_Result* zd_OverlapSphereWorld(i32 context, zd_World* world, zd_Sphere* sphere, i32 maxHits,
                                             zd_QueryParams* params) = 0;
    virtual zd_Sphere* zd_SphereNew() = 0;
    virtual void zd_SphereRelease(zd_Sphere* sphere) = 0;

    // vt+0xB4 (0x732F30 -> 0x881160): a box against a world, queued in `context` like the sphere's,
    // with room for `maxHits` hits (one per intersecting shape, discovery order). vt+0xB0 (0x732DB0 ->
    // 0x8812B0): the same against the given bodies only (their wrappers; the library bodies behind
    // them, 0x732A80). vt+0xEC / +0xF0: the box shape's make and release
    virtual zd_Result* zd_OverlapBoxWorld(i32 context, zd_World* world, zd_Box* box, i32 maxHits,
                                          zd_QueryParams* params) = 0;
    virtual zd_Result* zd_OverlapBoxBodies(i32 context, zd_Body* const* bodies, u32 bodyCount, zd_Box* box, i32 maxHits,
                                           zd_QueryParams* params) = 0;
    virtual zd_Box* zd_BoxNew() = 0;
    virtual void zd_BoxRelease(zd_Box* box) = 0;
    virtual void zd_ResultRelease(zd_Result* result) = 0;         // vt+0xB8
    virtual zd_Ray* zd_RayNew() = 0;                               // vt+0xBC (0x6441A0)
    virtual void zd_RayRelease(zd_Ray* ray) = 0;                   // vt+0xC0
    virtual zd_SphereSweep* zd_SphereSweepNew() = 0;               // vt+0xC4
    virtual void zd_SphereSweepRelease(zd_SphereSweep* sweep) = 0; // vt+0xC8
    virtual zd_CapsuleSweep* zd_CapsuleSweepNew() = 0;               // vt+0xCC (0x6440A0)
    virtual void zd_CapsuleSweepRelease(zd_CapsuleSweep* sweep) = 0; // vt+0xD0
    virtual zd_QueryParams* zd_QueryParamsNew() = 0;               // vt+0xF4 (0x643FA0)
    virtual void zd_QueryParamsRelease(zd_QueryParams* params) = 0;  // vt+0xF8

    // vt+0xFC (0x6446D0): runs the context's queued queries and fills their results.
    virtual void zd_QueriesRun(i32 context) = 0;

    // vt+0x10C (0x645530): RagdollMaxCount (DAT_00D32700, 5 by default; the engine option
    // `RagdollMaxCount:N`, a bare `RagdollMaxCount` 0), the enemy manager's ragdoll cap (+0x29C,
    // read at its reset 0x10292110)
    virtual u32 zd_RagdollMaxCountGet() const = 0;

    // vt+0x108 (0x643050): the velocity of speed `speed` that carries a point from `from` to `to`
    // under the vertical acceleration `gravity` (negative) on the shorter flight, false without one
    // (the spitter's spit, 0x100AE1E0)
    virtual bool zd_BallisticVelocityGet(f32 speed, core::Vec3 from, core::Vec3 to, f32 gravity,
                                         core::Vec3* out) const = 0;

    // The world's vt+0x2C (0x7312E0 -> 0x877B60): its gravity
    virtual void zd_WorldGravityGet(zd_World* world, core::Vec3* out) = 0;

    // The world's vt+0xC (0x730950; the world from vt+0x1C): the collisions between every body of
    // `a` and every body of `b` switched off (vt+0x14, 0x7307A0: the library's broadphase excludes
    // the pair, 0x8779F0), `flag` handed on (the armored zombie's thrown helmet and its body,
    // 0x1008CA20); vt+0x10 (0x7308E0): those of body `a` and every body of `b` (the spitter's
    // projectile and its owner's ragdoll, 0x1004A1B0)
    virtual void zd_WorldCollisionsOff(zd_World* world, zd_Entity* a, zd_Entity* b, bool flag) = 0;
    virtual void zd_WorldBodyCollisionsOff(zd_World* world, zd_Body* a, zd_Entity* b, bool flag) = 0;

protected:
    ~Interface() = default;
};

}  // namespace physics
