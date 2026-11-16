#pragma once

#include <memory>
#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/manifold.h"

// The narrowphase's record of a pair of bodies in contact (0x88BC70; docs/formats/motion_library.md
// 3, 8.4): the broadphase's pair entry (+8: body A, body B, their proxies' serials), its manifolds
// with the shape pair and key each belongs to (+0x38 / +0x3C, 0x10 bytes each), its index in its
// island's pair list (+0x5C) and its flags (+0x60: bit 0 a manifold of it is active). Each body
// keeps the records it's in, in the order they were made (0x903250).
namespace LyN::MotionLibrary {

class Body;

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

}  // namespace LyN::MotionLibrary
