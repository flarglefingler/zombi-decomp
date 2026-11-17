#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// Curve: a .crv resource (tag CRV_): samples (x, y, two parameters and the type of the segment to the next one) over a
// range, evaluated to a float (evaluate) or, for a colour curve, to a packed colour (evaluateColor).
// Loader 0xB61080; evaluation 0xB61450 (0xB61880 normalises x, 0xB614C0 interpolates the samples).
// Used for colour remapping, sound and gameplay tuning.
// Was: curve.h / curve.cpp.
// Specified in docs/formats/postprocess.md (Curves).
namespace LyN::K3D {

struct Curve {
    struct Sample {
        f32 x = 0, y = 0;        // pCurve->samples[i].posX / posY, both 0..1
        f32 param0 = 0, param1 = 0;
        u32 type = 1;  // segment to the next sample: 1 linear, 2 quadratic, 3 sine, 4 steps, 5 Bezier, 6 zero
    };

    f32 minX = 0, maxX = 1, minY = 0, maxY = 1;  // pCurve->minx / maxx / miny / maxy
    u32 flags = 0;  // pCurve->type: 1 wraps x, 8 disables the 0..1 clamp
    f32 marker = -1.0f;  // pCurve+0x1C, set with flag 4 (0x64F790)
    std::vector<Sample> samples;
    std::vector<u32> colors;  // pCurve+0x20 when version > 3 and flags & 2

    f32 evaluate(f32 x) const;
    u32 evaluateColor(f32 x) const;

private:
    f32 sampleNormalized(f32 x) const;
};

Curve parseCurve(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::K3D
