#pragma once

#include <vector>

#include "core/types.h"

// A shape's fills and strokes as triangle lists, in the shape's coordinates (twips), one batch per
// style in the order Flash draws them: each layer's fills by style, then its strokes.
namespace fire {

struct Shape;

struct ShapeMesh {
    struct Batch {
        bool line = false;  // a stroke (Shape::lines) or a fill (Shape::fills)
        u32 style = 0;      // 0-based index into the shape's fills or lines
        std::vector<f32> xy;  // triangle list, x y per vertex
    };
    std::vector<Batch> batches;
};

// FIRe tessellates at draw time, for the scale it's drawn at (a power of two of quarter pixels
// per twip, the mesh's cache key: 0xB3CCE0, 0xB53950, 0xB539F0): a scanline sweep (0xB3F210)
// cutting the fills into trapezoids between the edges with the even-odd rule, or non-zero for a
// DefineShape4 with the winding flag (0xB3F8B0), the curves flattened into 2^k segments by
// forward differencing (0xB3FDF0), k the least with 4^k >= max |P0 - 2C + P2| x 0.3536 over the
// tolerance, a quarter pixel at that scale, at most 14. [I] The sweep is the engine's own (the
// same trapezoids, in floats, not the exe's integer quarter pixels), and so is the stroke, one
// quad per flattened segment (FIRe's isn't traced): docs/deviations.md T30.
ShapeMesh tessellate(const Shape& shape, f32 quarterPixelsPerTwip);

}  // namespace fire
