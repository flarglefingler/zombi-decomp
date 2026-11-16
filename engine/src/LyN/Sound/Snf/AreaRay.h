#pragma once

#include <optional>

#include "Sound/Snf/FieldRuntime.h"

// The ray a sound field casts down onto its area mesh (docs/formats/sound.md, Sound fields, Runtime): the
// field's vt+0x6C (0x7A6370) into the K3D mesh ray (0x512940, K3D/Visual/GeometricRay.h) from 0x6DD790 (a
// point in the field's space) and 0x6DD800 (a world point), and the field's frame 0x6DF590 / 0x6DF500.
namespace LyN::Sound {

// The field's frame (0x835360 reads the matrix and the offset after the mesh key): the file's 16 floats with the
// rows made orthonormal (0x4B5D20: the second row from the third and the first, the third from the first two,
// each one unit), the offset as its translation, not scaled (0x62FD20)
LyN::Math::TrMatrix fieldFrame(const SoundField& field);

// 0x6DF590: a point of the field's space in the world (the field's transform, then its offset)
Gear::Vec3 fieldToWorld(const SoundWorld::Field& f, Gear::Vec3 point);

// 0x6DF500: a world point in the field's space (through the inverse the exe builds, 0x4E3CC0)
Gear::Vec3 worldToField(const SoundWorld::Field& f, Gear::Vec3 point);

// What a cast found: the triangle's area UIDs (0x511E00, `& 0xFFFF`) and where it hit
struct AreaRay {
    u16 area[2] = {};
    Gear::Vec3 world;       // the hit's position (the ray record's +0x00)
    Gear::Vec3 fieldPoint;  // the same in the field's space (0x6DF500: what 0x6DF5F0 compares with a bind's top)
};

// 0x6DD790: the ray down from a point of the field's space (the point goes to the world first: 0x6DF590), (0, 0, -1)
// long the field's ray depth (+0x290), cast through 0x7A6370 with the field's cached triangle (+0x2DC..+0x2E4)
std::optional<AreaRay> castFromField(const SoundWorld::Field& f, Gear::Vec3 point);

// 0x6DD800: the same from a world point
std::optional<AreaRay> castFromWorld(const SoundWorld::Field& f, Gear::Vec3 point);

}  // namespace LyN::Sound
