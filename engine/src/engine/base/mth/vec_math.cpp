#include "mth/vec_math.h"

#include <cmath>

namespace mth {

f32 MTH_VecNorm(core::Vec3* v) {
#pragma clang fp contract(off)
    if (!v) return 0.0f;
    const f32 x = v->x * v->x, y = v->y * v->y, z = v->z * v->z;
    return std::sqrt((x + y) + z);
}

}  // namespace mth
