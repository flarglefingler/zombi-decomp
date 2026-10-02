#pragma once

#include "core/math.h"
#include "snd/snf/field.h"

// A sound field's bind shapes (the classes 0x835C40 makes by m_loadedBindType; base 0x779210,
// vtable 0xD1F624): the door quads and the other shapes a bind's area changes over, in the field's
// local space. Each class has its own inside test (vt+4) and progression through the bind (vt+8);
// the base keeps the box (tag 7, +0x70 min, +0x7C max: absolute in the data, the third vector
// their middle) and the open level a door sets (+0x60, 1 from the constructor). docs/formats/sound.md,
// Sound fields.
namespace snd {

// The shape's vt+4, its own inside test of a local point:
//  - type 2 and 6 (0x84DD90): the quad p0 p1 p3 p2, the transition zones beyond each face (p0p1 out
//    along z × (p1 − p0) by depths 0 and 1, p2p3 along z × (p2 − p3) by depths 2 and 3), and the four
//    corner sectors (0xBBF910: radius the corner's depth, between its zone's side and that side
//    turned by the corner's angle, the angles of 1 and 2 negated). In the plane (z ignored).
//  - type 7 (0x856910): the quad p0 p1 p2 p3, or within the half-ellipse of either face (0x856EF0:
//    p0p1 with depths 0..2, p2p3 with depths 3..5).
//  - type 5 (0x852FB0): within depth 0 of the line p0p1 (in 3D), strictly between its ends.
//  - type 0 (0x84CA00): between the ends (inclusive) of the segment 0x84C170 picks: the nearest of
//    the point pairs, or with several, the blend of the nearest and the next one facing the same way.
// Other types: false (none in the data).
bool bindShapeInside(const SoundField::Bind& shape, core::Vec3 local);

// 0x6DDF80 (the field's bind of a layer, every frame): the point at or above the box's floor,
// strictly inside it in x and y, and inside the shape.
bool bindShapeHolds(const SoundField::Bind& shape, core::Vec3 local);
// 0x6DE010 (snf::Interface vt+0x28's bind search): the same, the point also at most `height`
// above the box's top.
bool bindShapeHolds(const SoundField::Bind& shape, core::Vec3 local, f32 height);

// 0x84C080, the last step of every shape's progression (vt+8): the progression p through the bind
// (0 on side 0, 1 on side 1, 0.5 at the quad) steepened by the bind's open level: clamp((1 /
// max(level, 1e-6)) · (p − 0.5) + 0.5, 0, 1). Open (1) it's p; shut (0) it steps from 0 to 1 at the
// quad, so one room isn't heard through a closed door.
f32 bindShapeOpenProgression(f32 progression, f32 openLevel);

// 0x779A90 (from snf::Interface vt+0x1C): the open level as the shape keeps it (+0x60), clamped to 0..1.
f32 bindShapeOpenLevel(f32 level);

}  // namespace snd
