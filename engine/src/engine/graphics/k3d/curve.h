#pragma once

#include <vector>

#include "res/resource.h"

// Curves (.crv, tag CRV_). Loader 0xB61080; evaluation 0xB61450 (0xB61880 normalises x,
// 0xB614C0 interpolates the samples). Used for colour remapping, sound and gameplay tuning.
namespace k3d {

struct Curve {
    struct Sample {
        f32 x = 0, y = 0;        // pCurve->samples[i].posX / posY, both 0..1
        f32 param0 = 0, param1 = 0;
        u32 type = 1;            // segment to the next sample: 1 linear, 2 quadratic, 3 sine, 4 steps, 5 Bezier, 6 zero
    };
    f32 minX = 0, maxX = 1, minY = 0, maxY = 1;  // pCurve->minx / maxx / miny / maxy
    u32 flags = 0;               // pCurve->type: 1 wraps x, 8 disables the 0..1 clamp
    std::vector<Sample> samples;

    f32 evaluate(f32 x) const;
};

Curve parseCurve(const res::Resource& resource);  // throws core::LoadError

}  // namespace k3d
