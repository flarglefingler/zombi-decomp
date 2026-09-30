#pragma once

#include <cmath>
#include <memory>
#include <unordered_map>

#include "big/archive.h"
#include "k3d/curve.h"

// The .crv curves the gamecode's tuning data names, each loaded once. The gamecode evaluates
// them with MTH_FloatCurve (ABI 746, exe 0xB61450: k3d::Curve::evaluate) and reads their
// ranges with MTH_FloatCurveMaxXGet / MaxYGet (748 / 749).
namespace rabbids {

class Curves {
public:
    explicit Curves(const big::Library& library) : library_(library) {}

    // Null for key 0 or a curve that can't be read (logged once).
    const k3d::Curve* get(u32 key);

private:
    const big::Library& library_;
    std::unordered_map<u32, std::unique_ptr<k3d::Curve>> cache_;
};

// MTH_FloatCurve on a curve the data may leave null: the gamecode tests the handle first and
// uses a fixed value instead (`ifNull`).
inline f32 evalCurve(const k3d::Curve* curve, f32 x, f32 ifNull) { return curve ? curve->evaluate(x) : ifNull; }

// FUN_100113d0: `from` moved toward `to` by at most `step`.
inline f32 moveToward(f32 from, f32 to, f32 step) {
    if (step < std::fabs(to - from)) return to - from >= 0 ? step * 1.0f + from : step * -1.0f + from;
    return to;
}

}  // namespace rabbids
