#pragma once

#include "FIRe/Tessellation/Mesh.h"

// Stroke (header): the exe's stroker as the tessellator uses it. `strokeWidth` is how wide a line is once the
// matrix has carried it across; `strokeEdges` is a line style's paths drawn as an outline, the edges the sweep
// then fills with the winding rule (docs/formats/fire.md 8.7, item 6; implemented in Stroke.cpp).
namespace LyN::FIRe::Tessellation {

// 0xB03F40: a line's width in units of the matrix's output (a b c d, 16.16): the length of the
// width carried across by the matrix, as (w, w), times 1/sqrt 2; a width of 0 stays 0
i32 strokeWidth(const i32 matrix[4], u16 widthTwips);

// 0xB521E0: a line style's paths drawn as an outline the way FIRe's stroker does (0xB48D10..0xB4A,
// round joins and round caps whatever the style says, at least one pixel wide, a line along a row or
// a column of a 1 or 3 pixel stroke snapped to the pixel centres): the outline's edges for the
// sweep, in the units of the matrix, whole matrix with no translation (a b c d in 16.16), the
// winding rule
EdgeNode* strokeEdges(Arena& arena, const i32 matrix[4], const FillPaths& record, u16 widthTwips);

}  // namespace LyN::FIRe::Tessellation
