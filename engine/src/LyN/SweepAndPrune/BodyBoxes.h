#pragma once

#include <array>

#include "Gear/Math/Math.h"
#include "Math/Vectors.h"

// BodyBoxes (header): the boxes the owners hand their sweep-and-prune reference (Manager::boxSet): nine floats, the
// first three unused, then the low corner and the high corner, in the body's space turned by its transform but not
// moved by it (the reference adds the position itself). The exe's three routines, which 0x6B3CB0 (a collision
// object's mesh) and 0x74D4E0 (a DYN's shapes) call:
//   boxTurned     a box through the transform's axes: its eight corners turned, the box around them (0xB76AE0)
//   sphereBox     a sphere: its centre turned, a radius either side (0xB755C0)
//   ellipsoidBox  an ellipsoid: the same with its largest radius (0xBBA200)
// A radius is scaled by the transform's largest scale when the shape asks for it.

namespace LyN::SweepAndPrune {

using BoxWords = std::array<f32, 9>;

BoxWords boxTurned(Gear::Vec3 low, Gear::Vec3 high, const LyN::Math::TrMatrix& transform);
BoxWords sphereBox(Gear::Vec3 center, f32 radius, const LyN::Math::TrMatrix& transform, bool scaleRadius);
BoxWords ellipsoidBox(Gear::Vec3 center, Gear::Vec3 radii, const LyN::Math::TrMatrix& transform, bool scaleRadius);

}  // namespace LyN::SweepAndPrune
