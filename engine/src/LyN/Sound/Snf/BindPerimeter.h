#pragma once

#include "Gear/Math/Math.h"
#include "Sound/Snf/BindShape.h"
#include "Sound/Snf/Field.h"

// The type 4 bind shape, a perimeter (the class 0x850AA0 makes, vtable 0xCB1704): a closed polygon of
// the field's points with the bind-space tree of tag 1 over it, within a depth of whose edges the sound
// passes from one area to the other (the M10 Tower beach's `UnderPerimeter` and `UnderPerimeter2`, the Brick
// Lane street's `perimeter`). docs/formats/sound.md, Sound fields, Bind shapes. Private to Sound/Snf;
// BindShape.cpp and BindProgress.cpp dispatch to it by the shape's type.
//   perimeterInside         vt+4: the inside test, which also records where the position was found
//   perimeterProgression    vt+8: the progression across the nearest edge or vertex
//   perimeterSidePoints     vt+0xC: the two points beside the first vertex
namespace LyN::Sound {

// vt+4 (0x852460): the position's x and y within the larger of depths 1 and 3 of an edge of the polygon (in
// the middle of the edge's extent) or of a vertex, looking only at the edges and vertices of the leaf of the
// tree the position falls to. Writes the shape's record of the position (the progression reads it).
bool perimeterInside(const SoundField::Bind& shape, Gear::Vec3 local);

// vt+8 (0x8512A0): from that record, the nearest of the leaf's edges (or vertices) from the one found on, and
// the progression across it: within depth 0 (2) of it 0.5, then rising to 1 (falling to 0) at depth 1 (3)
// and beyond, on the side the cross product of the edge and the position's offset is not positive (positive)
// on. The slot point is the foot of the position on the edge pushed out by depth 0 (2) along the edge's
// normal (the vertex pushed out along the direction to the position). Unlike the other shapes it doesn't
// apply the bind's open level (0x84C080 isn't called).
void perimeterProgression(const SoundField::Bind& shape, Gear::Vec3 local, Gear::Vec3 forward, BindFrame& out);

// vt+0xC (0x850BF0): the two points beside the first vertex, along the bisector of its two edges' normals
// by depth 1 either way.
int perimeterSidePoints(const SoundField::Bind& shape, Gear::Vec3 (&points)[4]);

}  // namespace LyN::Sound
