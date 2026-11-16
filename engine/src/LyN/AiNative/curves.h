#pragma once

#include <memory>
#include <unordered_map>

#include "BigFile/Archive.h"
#include "K3D/Curve.h"

// The .crv curves the gamecode's reflection data and the SCR scripts name, each loaded once (the
// world's, wor::Objects::curves): for ai::EngineInterface::curveGet (a stand-in for the engine
// resolving a .reflx's curve fields when it applies it), which the gamecode evaluates with
// MTH_FloatCurve (Math/float_curve.h), and for the SCR's curve natives (Math/MathNatives.h).
namespace LyN::AiNative {

class Curves {
public:
    explicit Curves(const LyN::BigFile::Library& library) : library_(library) {}

    // Null for key 0 or a curve that can't be read (logged once).
    const LyN::K3D::Curve* get(u32 key);
    LyN::K3D::Curve* getMutable(u32 key) { return const_cast<LyN::K3D::Curve*>(get(key)); }

private:
    const LyN::BigFile::Library& library_;
    std::unordered_map<u32, std::unique_ptr<LyN::K3D::Curve>> cache_;
};

}  // namespace LyN::AiNative
