#pragma once

#include <vector>
#include <memory>
#include <bit>

#include "Gear/Types.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/RigidBody.h"

// Contacts (header): Contact, ManifoldPoint, Manifold, ContactRecord.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   contact.h                          Contact
//   manifold.h                         ManifoldPoint, Manifold
//   contact_record.h                   ContactRecord
//   contact_reduction.h                (no class of its own)

namespace LyN::MotionLibrary {

class Body;
struct ContactRecord;

// A contact point as the pair routines write it (0x30 bytes, docs/formats/motion_library.md 8.4):
// the normal from shape A to shape B, the signed separation (negative: penetrating), the points on
// A and on B in the world, a feature id (0 from the mesh routines) and a key (0xFFFF0000 for a
// convex pair; triangle << 16 | its coplanar patch for a mesh).
struct Contact {
    Vec3 normal;           // +0
    f32 separation = 0;    // +0xC
    Vec3 pointA;           // +0x10
    u32 featureId = 0;     // +0x1C
    Vec3 pointB;           // +0x20
    u32 key = 0;           // +0x2C

    u16 patch() const { return u16(key & 0xFFFF); }
    u16 triangle() const { return u16(key >> 16); }
};

// The most contacts one pair of shapes gives (0x88BA60: the buffer of 500)
constexpr u32 kMaxContacts = 500;

// 0x90F220: a swapped routine's contacts turned back to the pair's order (points exchanged, the
// normal negated)
inline void swapContacts(Contact* begin, Contact* end) {
    for (Contact* c = begin; c < end; c++) {
        const Vec3 a = c->pointA;
        c->pointA = c->pointB;
        c->pointB = a;
        c->normal = {-c->normal.x, -c->normal.y, -c->normal.z};
    }
}

// A contact manifold (0x120 bytes from the narrowphase's pool, 0x88B570; docs/formats/motion_library.md
// 8.4): up to four points, each in its two bodies' frames with its normal impulse kept from the
// last solve, the count (+0x110) and the flags (+0x114: bit 0, both shapes' entries respond).
struct ManifoldPoint {        // +0x10 + 0x40·i
    Vec3 normal;              // +0: from A to B, in the world
    f32 separation = 0;       // +0xC
    Vec3 localA;              // +0x10: the point on A in A's body frame
    u32 featureId = 0;        // +0x1C
    Vec3 localB;              // +0x20: on B in B's body frame
    u32 key = 0;              // +0x2C
    f32 impulse = 0;          // +0x30: the normal impulse the last solve left (0x90D170)
    u32 rowSlot = 0;          // +0x34: its λ slot in the current solve (0x90C6D0)
    u16 shapeA = 0, shapeB = 0;  // +0x38, +0x3A: the shapes' entry indices
};

struct Manifold {
    ContactRecord* record = nullptr;  // +0
    ManifoldPoint points[4];          // +0x10
    u32 count = 0;                    // +0x110
    enum : u8 { Active = 0x1 };
    u8 flags = 0;                     // +0x114

    // 0x909600: the contacts taken as its points (count ≤ 4): their local points relative to
    // the bodies (each component the row's dot with p − T, summed (y + x) + z), each impulse the
    // old point's of the same feature id (the old slots 3, 2, 1, 0 in turn, the lowest winning;
    // 0 when none), the slot 0
    void update(const Body& a, const Body& b, u16 shapeA, u16 shapeB, const Contact* contacts, u32 n);
};

// The narrowphase's record of a pair of bodies in contact (0x88BC70; docs/formats/motion_library.md
// 3, 8.4): the broadphase's pair entry (+8: body A, body B, their proxies' serials), its manifolds
// with the shape pair and key each belongs to (+0x38 / +0x3C, 0x10 bytes each), its index in its
// island's pair list (+0x5C) and its flags (+0x60: bit 0 a manifold of it is active). Each body
// keeps the records it's in, in the order they were made (0x903250).
struct ContactRecord {
    Body* bodyA = nullptr;  // +8
    Body* bodyB = nullptr;  // +0xC
    u32 serialA = 0;        // +0x10
    u32 serialB = 0;        // +0x14

    struct Slot {
        u16 shapeA = 0, shapeB = 0;  // +0, +2
        u32 key = 0;                 // +4: 0 for a convex pair, the patch (or the full key) for a mesh's
        std::unique_ptr<Manifold> manifold;  // +8
    };

    std::vector<Slot> manifolds;  // +0x38 / +0x3C

    i32 island = -1;  // +0x5C: the index in its island's pair list

    // +0x60: 0x1 a manifold is active; 0x2 [open] set by none of the contact paths (the islands and
    // the solver skip such a record)
    enum : u8 { AnyActive = 0x1, Flag2 = 0x2 };
    u8 flags = 0;

    // 0x8FC760: the manifold of (shape A, shape B, key), the first from the start
    Manifold* find(u16 shapeA, u16 shapeB, u32 key) const;

    // 0x88BC10 / 0x88B570 then 0x8FC460: a new manifold (no points) appended under the key
    Manifold* add(u16 shapeA, u16 shapeB, u32 key);

    // 0x8FCB80: the slot of (shape A, shape B, key) nearest the end replaced by the last one, its
    // manifold freed (0x88BEB0)
    void remove(u16 shapeA, u16 shapeB, u32 key);

    // 0x909D00: every manifold of the shape pair freed (0x8FCB00, from the end, until none is left)
    void removeShapePair(u16 shapeA, u16 shapeB);

    // 0x8FC4B0 (through 0x8FC7E0): every manifold freed, the list emptied
    void clear();

    // 0x909270: a mesh pair's contacts sorted by key (qsort; the whole key when `fullKey`, a
    // heightfield's, else the patch), the shape pair's manifolds whose key the contacts lack freed,
    // then one manifold per key run (> 4 contacts reduced, 0x909880) updated (0x909600)
    void updateMeshManifolds(Contact* contacts, u32 count, u16 shapeA, u16 shapeB, bool fullKey);

    // A manifold's +0x114 bit 0: both entries collidable and responding (flags 0x2 and 0x8)
    bool shapesRespond(u16 shapeA, u16 shapeB) const;
};

// 0x90FED0: four of `n` points kept: their centroid; the extremes along `normal`'s perpendicular
// (0x90A130, normalised) turned about it by 0.6456 rad (0x8E7FE0); then the extremes along the
// line those two span and across it (the first of equals winning each). The manifolds' reduction
// (0x909880, the contacts' points on A and the first contact's normal) and the convex face
// clipping's (0x90FC70, the clipped points and the reference face's normal) call it.
template <class Point>
void pickFour(u32 n, Point point, Vec3 normalIn, u32 out[4]) {
    V4 sum{0, 0, 0, 0}, num{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        sum = sum + V4::from(point(i));
        num = num + V4::splat(1.0f);
    }

    const V4 centre = sum / num;
    const V4 normal = V4::from(normalIn);
    const V4 t = perpendicular(normal);
    const V4 u = (V4::splat(1.0f) / sqrt4(dot4(t, t))) * t;
    const Matrix3 turn = axisAngle(normalIn, std::bit_cast<f32>(0x3F2548D0u));  // 0.6456 rad
    const M34 rows{V4::from(turn.row[0]), V4::from(turn.row[1]), V4::from(turn.row[2])};
    const V4 dir = mulRows(rows, u);

    // The extremes along dir
    V4 lo = V4::splat(3.4028235e38f), hi = V4::splat(-3.4028235e38f);
    V4 loPoint{0, 0, 0, 0}, hiPoint{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        const V4 p = V4::from(point(i));
        const V4 proj = dot4(p - centre, dir);
        if (0.0f <= (lo - proj).x) {
            lo = proj;
            loPoint = p;
        }

        if (0.0f <= (proj - hi).x) {
            hi = proj;
            hiPoint = p;
        }
    }

    // The extremes along the line between them and across it
    const V4 e = loPoint - hiPoint;
    const V4 f = cross4(normal, e);
    f32 minE = 3.4028235e38f, maxE = -3.4028235e38f, minF = 3.4028235e38f, maxF = -3.4028235e38f;

    out[0] = out[1] = out[2] = out[3] = 0;
    for (u32 i = 0; i < n; i++) {
        const V4 d = V4::from(point(i)) - centre;
        const f32 pe = dot3(d, e), pf = dot3(d, f);
        if (0.0f <= minE - pe) {
            minE = pe;
            out[0] = i;
        }

        if (0.0f <= pe - maxE) {
            maxE = pe;
            out[1] = i;
        }

        if (0.0f <= minF - pf) {
            minF = pf;
            out[2] = i;
        }

        if (0.0f <= pf - maxF) {
            maxF = pf;
            out[3] = i;
        }
    }
}

// 0x909880: more than four contacts reduced to four by 0x90FED0 (their centroid; the extremes
// along the first normal's perpendicular turned by 0.6456 rad, then along the line those two span
// and across it), copied to the first four slots
void reduceContacts(Contact* contacts, u32& count);

}  // namespace LyN::MotionLibrary
