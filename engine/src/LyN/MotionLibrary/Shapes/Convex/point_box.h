#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// The box round a run of points as the hull's code walks it (quickhull's bounds 0x8F42F0, the
// shape's box in 0x8F5D10): from the first point, a later one lowers a minimum unless
// v − min ≥ 0 and raises a maximum when v − max ≥ 0 (the comparisons on the differences, so a NaN
// lowers a minimum and never raises a maximum).
namespace LyN::MotionLibrary {

inline void pointBox(const Vec3* p, u32 count, Vec3& min, Vec3& max) {
    min = max = p[0];
    for (u32 i = 1; i < count; i++) {
        const Vec3 v = p[i];
        if (!(v.x - min.x >= 0.0f)) min.x = v.x;
        if (!(v.y - min.y >= 0.0f)) min.y = v.y;
        if (!(v.z - min.z >= 0.0f)) min.z = v.z;
        if (v.x - max.x >= 0.0f) max.x = v.x;
        if (v.y - max.y >= 0.0f) max.y = v.y;
        if (v.z - max.z >= 0.0f) max.z = v.z;
    }
}

}  // namespace LyN::MotionLibrary
