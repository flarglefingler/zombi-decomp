#pragma once

#include "Gear/Math/Math.h"

// MTH's vector natives of the AI function table (Abi/AiFunctionTable.h).
namespace LyN::Math {

// 823 (0x653680 -> 0x478EA0): the length: (x·x + y·y) + z·z in floats, then its square root
f32 MTH_VecNorm(Gear::Vec3* v);

// 826 (0x653870 -> 0x498CB0): 1 when each component's magnitude is at most 0.0001 (0xC94B14)
i64 MTH_VecNullEpsilon(const Gear::Vec3* v);

// 814 (0x652FA0): a − b (SUBSS each), its length as MTH_VecNorm's
f32 MTH_VecDistance(Gear::Vec3* a, Gear::Vec3* b);

// 0xB6BE70: `from` turned toward `to` by t of the angle between them, its length the lerp of
// theirs. With `clamp`, t is kept to 0..1 first (a NaN passes). A null `from` (every component
// within 1e−7, 0x498CB0) gives `to`, a null `to` gives `from`; otherwise the axis is from × to
// (0x4CF210), and when that's null within 1e−5 the result is `from` for a positive dot, else the
// axis (0, from.z, −from.y), or (−from.z, 0, from.x) when that's null within 0.001; the axis
// normalised (0x498C00), the rotation of the angle from `from` to `to` about it (0xB6BCD0) × t
// (0xB62C90) applied to `from` (0x479230). Then a null result is zero, else it's normalised
// (0x498B70) and scaled (0x47ECD0) to (|to| − |from|) × t' + |from| (each √ of 0x478EA0), t' the
// unclamped t kept to 0..1 again.
Gear::Vec3 vecBlendRotate(const Gear::Vec3& from, const Gear::Vec3& to, f32 t, bool clamp);

// 812 (0x652DE0 -> 0xB6C220): vecBlendRotate(from, to, t, clamped) into `out`
void MTH_VecBlendRotate(const Gear::Vec3* from, const Gear::Vec3* to, f32 t, Gear::Vec3* out);

}  // namespace LyN::Math
