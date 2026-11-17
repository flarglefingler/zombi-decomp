#pragma once

#include <vector>

#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Math.h"

// The contact queries' shape routines (docs/formats/motion_library.md 7.1), dispatched on the
// target's type like 0x8C6C60 (a sphere cast) and 0x8C6EC0 (a capsule cast): the cast shape and
// the target in the target's frame, the cast's direction and length (the record's +0x60 / +0x6C
// after the descriptor went into the frame). The contacts go to `out` (0x30 bytes each as the pair
// routines write them: the normal, the separation, the point on the cast shape at +0x10, the one on
// the target at +0x20); the routines before the target's type is decoded give none.
namespace LyN::MotionLibrary {

class Shape;
struct BoxCast;
struct Material;

struct CastMotion {
    V4 dir;          // record +0x60, the w lane cleared
    f32 length = 0;  // +0x6C
    u32 maxHits = 30;  // +0x50: the contacts a routine stops at (0x8E0DA0)

    // The cast shape's box in the target's frame (the descriptor's, 0x8E1C50 / 0x8E19F0): its centre
    // and half extents max - (min + max) * 0.5, which a mesh's tree is asked with (0x886F60)
    Vec3 boxCentre, halfExtent;

    // The cast shape's material (the record's +0x30 / +0x38 hold its group and rules): a mesh's
    // triangles with a material of their own are tested against it (null: no test)
    const Material* castMaterial = nullptr;
};

// 0x8C6C60: a sphere (its centre in the target's frame, the radius) against `target`
void contactsSphere(const Shape& target, V4 centre, f32 radius, const CastMotion& motion, std::vector<Contact>& out);

// 0x8C6EC0: a capsule (its axis' ends p0, p1 in the target's frame, the radius)
void contactsCapsule(const Shape& target, V4 p0, V4 p1, f32 radius, const CastMotion& motion,
                     std::vector<Contact>& out);

// 0x8C6A00: a box (its axes, centre and half extents in the target's frame, contact_box.h) against
// `target`; the cast's direction and length only reach a mesh's candidates
void contactsBox(const Shape& target, const BoxCast& box, const CastMotion& motion, std::vector<Contact>& out);

}  // namespace LyN::MotionLibrary
