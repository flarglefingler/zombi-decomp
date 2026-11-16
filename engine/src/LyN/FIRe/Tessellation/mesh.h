#pragma once

#include <vector>

#include "FIRe/Tessellation/Segments.h"

namespace LyN::FIRe::Tessellation {

// The device byte +0x12E (4: the glyph place's subpixels, docs/formats/fire.md 4.1) shifted left
// 14 is the curves' tolerance (0xB3F210)
constexpr i32 kTolerance = 4 << 14;

// 0xB3CDB0: the meshes of a shape's styles at a scale (16.16): per style record in order, the
// triangles of a fill, two floats a vertex in integer units of the scale; a style without paths
// and a stroke (flag bit 0, meshed by the stroker) have none. A fill's triangles begin with the
// ones of no area that 0xB3E2B0 makes (strip.h).
std::vector<std::vector<f32>> tessellateFills(const std::vector<FillPaths>& records, u32 scale);

}  // namespace LyN::FIRe::Tessellation
