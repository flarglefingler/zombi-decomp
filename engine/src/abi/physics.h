#pragma once

#include "abi/handles.h"
#include "core/math.h"

// physics::Interface: the physics library's queries, as the DLL asks the registry for them under
// that name (global 0x1039A0B8; the exe's object is 0x63FB60, vtable 0xC94840). Only what the
// gamecode uses is here: the ray the puppet's ground snap casts (Steering, 0x10282250), which
// goes: a ray (vt+0xBC) set to the segment (ray vt+8), query params (vt+0xF4) that ignore the
// puppet's own bodies (params vt+0xC), world 0 (vt+0x1C), both committed (ray vt+0x10, params
// vt+8), the cast (vt+0x84, context 0, one hit), the context's queries run (vt+0xFC), then the
// result read (vt+0x14 count, vt+0x18 hit) and everything released (vt+0xB8, +0xF8, +0xC0).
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

protected:
    ~zd_Ray() = default;
};

// A query's filter (vtable 0xC94A20; default query mask 0x52801).
class zd_QueryParams {
public:
    // vt+8 (0x733D30): builds the library filter before the cast.
    virtual void zd_Commit() = 0;
    // vt+0xC (0x732740): ignores the object's bodies (its class-0x44 modifiers).
    virtual void zd_IgnoreObject(zd_OBJ* object) = 0;

protected:
    ~zd_QueryParams() = default;
};

// A cast hit (0x38 bytes in the original: +0x1C the position, +0x28 the normal, +0x34 a
// fraction [I]).
struct zd_CastHit {
    core::Vec3 position;
    core::Vec3 normal;
};

// A cast's result (vtable 0xCA23D8), filled when its context's queries run.
class zd_Result {
public:
    virtual i32 zd_CountGet() const = 0;              // vt+0x14
    virtual const zd_CastHit* zd_HitGet(i32 i) const = 0;  // vt+0x18

protected:
    ~zd_Result() = default;
};

class Interface {
public:
    virtual zd_World* zd_WorldGet(i32 index) = 0;  // vt+0x1C (0x645820)
    // vt+0x84 (0x644330 -> 0x7336A0): a ray against a world, queued in query context `context`
    // with room for `maxHits` hits.
    virtual zd_Result* zd_CastRayWorld(i32 context, zd_World* world, zd_Ray* ray, i32 maxHits,
                                       zd_QueryParams* params) = 0;
    virtual void zd_ResultRelease(zd_Result* result) = 0;         // vt+0xB8
    virtual zd_Ray* zd_RayNew() = 0;                               // vt+0xBC (0x6441A0)
    virtual void zd_RayRelease(zd_Ray* ray) = 0;                   // vt+0xC0
    virtual zd_QueryParams* zd_QueryParamsNew() = 0;               // vt+0xF4 (0x643FA0)
    virtual void zd_QueryParamsRelease(zd_QueryParams* params) = 0;  // vt+0xF8
    // vt+0xFC (0x6446D0): runs the context's queued queries and fills their results.
    virtual void zd_QueriesRun(i32 context) = 0;

protected:
    ~Interface() = default;
};

}  // namespace physics
