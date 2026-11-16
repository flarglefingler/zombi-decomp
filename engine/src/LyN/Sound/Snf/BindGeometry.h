#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Sound/Snf/Field.h"

// The plane geometry the sound field's bind shapes share (the SNF classes 0x835C40 makes,
// docs/formats/sound.md, Sound fields): the single-precision helpers the shapes' inside tests
// (vt+4, bind_shape.cpp) and progressions (vt+8, bind_progress.cpp) call, with the exe's operation
// order (no fused multiply-adds, CMakeLists.txt). Private to Sound/Snf.
namespace LyN::Sound::Bindgeo {

struct V3 {
    f32 x = 0, y = 0, z = 0;
};

inline V3 v3(Gear::Vec3 v) { return {v.x, v.y, v.z}; }
inline V3 flat(Gear::Vec3 v) { return {v.x, v.y, 0.0f}; }
inline Gear::Vec3 vec(const V3& v) { return {v.x, v.y, v.z}; }

// The shape's arrays as the exe reads them (+0x14 the points, +0x38 the depths, +0x40 the angles).
// [I] An index past the data's array reads 0 (the exe would read past it; the shipped shapes have
// every entry their type reads).
f32 at(const std::vector<f32>& a, size_t i);
Gear::Vec3 point(const SoundField::Bind& s, size_t i);

// 0xBBF7F0: p inside the quad a b c d (either winding, 1e-7 of slack), in the plane
bool inQuad(const V3& p, const V3& a, const V3& b, const V3& c, const V3& d);

// 0x478EA0: the squared length
f32 lengthSq(const V3& v);

// 0x498B10 with 0xDB9350 = (0, 0, 1) (set by 0xC5A6D0): z × v
V3 upCross(const V3& v);

// 0x498C00: the vector over its length, in place; a null vector becomes zero
V3 normalized(const V3& v);

// 0x4B5CB0: the same without the null check (a null vector gives NaN)
V3 normalizedUnchecked(const V3& v);

// 0x498B10: a × b
V3 cross(const V3& a, const V3& b);
f32 dot(const V3& a, const V3& b);

// 0x4A6B20: the length of the vector's x and y
f32 length2D(f32 x, f32 y);

// 0xB6BCD0: the signed angle between two vectors about z (DAT_00DB9350), in radians
f32 signedAngle(const V3& a, const V3& b);

// 0x47EBF0: p + n · d
V3 offset(const V3& p, const V3& n, f32 d);

// The side normal 0x84DD90 builds for an edge: z × (to − from) / |to − from|
V3 sideNormal(const V3& from, const V3& to);

// 0xBBF910: p within `radius` of c, in the sector from c's edge (e − c) to that edge turned by `angle`
bool inSector(const V3& p, const V3& c, const V3& e, f32 radius, f32 angle);

// 0x479410: the distance between two points
f32 distance(const V3& a, const V3& b);

// 0x779910: p's position along a→b, as a fraction of its length
f32 alongFraction(const V3& p, const V3& a, const V3& b);

// 0x856EF0: how far inside the half-ellipse on the face a→b's normal side p is, 1 at the face's middle
// down to 0 at its edge; 0 outside. Depths: [0] along towards a, [1] across, [2] along towards b.
// `out` (when given) receives the point of the face's line the position projects onto.
f32 halfEllipse(const V3& p, const V3& a, const V3& b, const f32* dep, V3* out);

// 0x853B50: the bilinear coordinates (s along A→B, t along A→D) of p in the quad A B C D (C = D + the
// far side), the quadratic solved as the exe does
void quadCoordinates(const V3& a, const V3& b, const V3& c, const V3& d, const V3& p, f32& s, f32& t);

// 0x84C170: the segment a type-0 shape tests a point against
bool zeroSegment(const SoundField::Bind& s, const V3& p, V3& a, V3& b);

}  // namespace LyN::Sound::Bindgeo
