#pragma once

#include <memory>
#include <unordered_map>

#include "big/archive.h"
#include "k3d/curve.h"

// The .crv curves the gamecode's reflection data names, each loaded once, for
// ai::EngineInterface::zd_CurveGet (a stand-in for the engine resolving a .reflx's curve fields
// when it applies it). The gamecode evaluates them with MTH_FloatCurve (mth/float_curve.h).
namespace ai {

class Curves {
public:
    explicit Curves(const big::Library& library) : library_(library) {}

    // Null for key 0 or a curve that can't be read (logged once).
    const k3d::Curve* get(u32 key);
    k3d::Curve* getMutable(u32 key) { return const_cast<k3d::Curve*>(get(key)); }

private:
    const big::Library& library_;
    std::unordered_map<u32, std::unique_ptr<k3d::Curve>> cache_;
};

}  // namespace ai
