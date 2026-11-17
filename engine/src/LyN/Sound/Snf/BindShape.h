#pragma once

#include <functional>
#include <optional>

#include "Gear/Math/Math.h"
#include "Sound/Snf/Field.h"
#include "Sound/Snf/FieldRuntime.h"

// The sound field's bind shapes and the ray a field casts onto its area mesh.
//   bindShapeInside ...     the shapes of a bind (the doors): the classes 0x835C40 makes, behind one function each
//                           for the inside test (vt+4), the progression through the bind (vt+8), the side points
//                           (vt+0xC) and the box test; BindFrame is what a progression writes into the layer
//   finishBindShape         what the exe computes once a shape is read
//   fieldFrame, fieldToWorld, worldToField   the field's frame and the two conversions through it
//   AreaRay, castFromField, castFromWorld    the ray down onto the area mesh and what it found
// Was: BindShape.h (BindFrame and the shape functions), AreaRay.h (AreaRay and the casts; this part is the one that
// includes Sound/Snf/FieldRuntime.h).
// Specified in docs/formats/sound.md (Sound fields, Bind shapes, Runtime).

namespace LyN::Sound {

// A sound field's bind shapes (the classes 0x835C40 makes by m_loadedBindType; base 0x779210,
// vtable 0xD1F624): the door quads and the other shapes a bind's area changes over, in the field's
// local space. Each class has its own inside test (vt+4, BindShape.cpp), progression through the bind
// (vt+8) and side points (vt+0xC) (BindProgress.cpp); the base keeps the box (tag 7, +0x70 min, +0x7C
// max: absolute in the data, the third vector their middle) and the open level a door sets (+0x60, 1
// from the constructor). docs/formats/sound.md, Sound fields.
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
//  - type 4 (0x852460, BindPerimeter.h): within the larger of depths 1 and 3 of the edges and vertices of a
//    polygon, through its bind-space tree.
// Other types: false (none in the data).
bool bindShapeInside(const SoundField::Bind& shape, Gear::Vec3 local);

// 0x6DDF80 (the field's bind of a layer, every frame): the point at or above the box's floor,
// strictly inside it in x and y, and inside the shape.
bool bindShapeHolds(const SoundField::Bind& shape, Gear::Vec3 local);

// 0x6DE010 (snf::Interface vt+0x28's bind search): the same, the point also at most `height`
// above the box's top.
bool bindShapeHolds(const SoundField::Bind& shape, Gear::Vec3 local, f32 height);

// 0x84C080, the last step of every shape's progression (vt+8): the progression p through the bind
// (0 on side 0, 1 on side 1, 0.5 at the quad) steepened by the bind's open level: clamp((1 /
// max(level, 1e-6)) · (p − 0.5) + 0.5, 0, 1). Open (1) it's p; shut (0) it steps from 0 to 1 at the
// quad, so one room isn't heard through a closed door.
f32 bindShapeOpenProgression(f32 progression, f32 openLevel);

// 0x779A90 (from snf::Interface vt+0x1C): the open level as the shape keeps it (+0x60), clamped to 0..1.
f32 bindShapeOpenLevel(f32 level);

// What a shape's progression (vt+8) writes into the layer state (the 0x38-byte block at +0x58): the
// progression, the angle to the door (the shapes whose transition flag has bit 0) and the positions
// the sound is heard from: slot 0 for the progression towards side 1 (the shape's far face), slot 1
// towards side 0, in the field's local space (the exe converts them to world, 0x6DF590). A slot the
// shape leaves alone keeps what the caller put there (the listener).
struct BindFrame {
    f32 progression = 0;
    f32 angle = 0;
    bool written[2] = {false, false};
    Gear::Vec3 points[2];
};

// An evaluator for a bind's curve reference (a .crv key): the curve at x.
using BindCurveFn = std::function<f32(u32 curveKey, f32 x)>;

// vt+8 (0x84C970 type 0, 0x84CBC0 type 2, 0x8512A0 type 4, 0x852B40 type 5, 0x8546C0 type 6, 0x8562F0 type 7): the
// progression of the listener at `local` (z included: the exe passes the field-space position raised by
// the field's activator z) through the bind, steepened by `openLevel` (not by the type 4 shape's); `forward` is the listener's
// facing in the field's space (for the angle).
void bindShapeProgression(const SoundField::Bind& shape, f32 openLevel, Gear::Vec3 local, Gear::Vec3 forward,
                          const BindCurveFn& curve, BindFrame& out);

// vt+0xC: the points the shape gives for probing the areas beside it (0x84C010 type 0: the first pair;
// 0x850BF0 type 4: the two points beside the polygon's first vertex; 0x852AB0 type 5: its second pair; 0x853210 types 2 and 6: the middle of the transition zone's far end
// on each face; 0x8560B0 type 7: the apex of each face's half-ellipse). Local space; returns the count.
int bindShapeSidePoints(const SoundField::Bind& shape, Gear::Vec3 (&points)[4]);

// What the exe computes once a shape is read: the mid-line of a type 6 / 7 shape (0x854390, 0x8577B0),
// its face corners' progressions (0x854200, 0x856120) and a type 7's face anchors (0x857AE0).
void finishBindShape(SoundField::Bind& shape);

// ---- AreaRay ----

// The ray a sound field casts down onto its area mesh (docs/formats/sound.md, Sound fields, Runtime): the
// field's vt+0x6C (0x7A6370) into the K3D mesh ray (0x512940, K3D/Visual/GeometricRay.h) from 0x6DD790 (a
// point in the field's space) and 0x6DD800 (a world point), and the field's frame 0x6DF590 / 0x6DF500.

// The field's frame (0x835360 reads the matrix and the offset after the mesh key): the file's 16 floats with the
// rows made orthonormal (0x4B5D20: the second row from the third and the first, the third from the first two,
// each one unit), the offset as its translation, not scaled (0x62FD20)
LyN::Math::TrMatrix fieldFrame(const SoundField& field);

// 0x6DF590: a point of the field's space in the world (the field's transform, then its offset)
Gear::Vec3 fieldToWorld(const SoundWorld::Field& worldField, Gear::Vec3 position);

// 0x6DF500: a world point in the field's space (through the inverse the exe builds, 0x4E3CC0)
Gear::Vec3 worldToField(const SoundWorld::Field& worldField, Gear::Vec3 position);

// What a cast found: the triangle's area UIDs (0x511E00, `& 0xFFFF`) and where it hit
struct AreaRay {
    u16 area[2] = {};
    Gear::Vec3 world;       // the hit's position (the ray record's +0x00)
    Gear::Vec3 fieldPoint;  // the same in the field's space (0x6DF500: what 0x6DF5F0 compares with a bind's top)
};

// 0x6DD790: the ray down from a point of the field's space (the point goes to the world first: 0x6DF590), (0, 0, -1)
// long the field's ray depth (+0x290), cast through 0x7A6370 with the field's cached triangle (+0x2DC..+0x2E4)
std::optional<AreaRay> castFromField(const SoundWorld::Field& worldField, Gear::Vec3 position);

// 0x6DD800: the same from a world point
std::optional<AreaRay> castFromWorld(const SoundWorld::Field& worldField, Gear::Vec3 position);

}  // namespace LyN::Sound
