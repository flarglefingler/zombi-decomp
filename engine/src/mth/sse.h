#pragma once

#include <cmath>

#include "core/types.h"

// The SSE approximations the exe's maths refines with a Newton step: rcpps (1/x to 12 bits) and
// rsqrtps (1/√x to 12 bits). Their results differ between CPU vendors (and models), so the
// original itself isn't bit-identical across machines (docs/formats/motion_library.md 7). [I] We
// take the exact IEEE quotient as the instruction's result, which every machine computes the
// same, then the exe's own refinement (docs/deviations.md #10).
namespace mth {

inline f32 rcpps(f32 x) { return 1.0f / x; }
inline f32 rsqrtps(f32 x) { return 1.0f / std::sqrt(x); }

}  // namespace mth
