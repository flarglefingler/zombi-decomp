#pragma once

#include <vector>

#include "FIRe/Swf/Shape.h"
#include "FIRe/Tessellation/Mesh.h"

// A shape read the way FIRe's path builder reads it: ShapePaths (a shape's styles numbered as the exe numbers them,
// each with its paths and its flag byte) and StyleRef (what a numbered style is, a fill or a line of the SWF shape),
// both made by buildShapePaths (the builder 0xB4DD40..0xB4E6E0 fed by the reader 0xB0CC50, laid out by 0xB4DFB0).
// The meshes of the records come from tessellateFills (Mesh.h). Specified by docs/formats/fire.md 8.7, step 1.
// Was: shape_paths.h, shape_paths.cpp.

namespace LyN::FIRe::Tessellation {

// What a style record of the exe's shape data is: a fill or a line of the SWF shape
struct StyleRef {
    bool line = false;
    u32 index = 0;  // 0-based into Shape::fills or Shape::lines
};

// A shape read the way FIRe reads it (0xB0CC50 feeding the path builder 0xB4DD40..0xB4E6E0,
// laid out by 0xB4DFB0): per style id (fills and lines numbered table by table, 1-based) its paths
// and flag byte. `styles[i]` is what record i is.
struct ShapePaths {
    std::vector<FillPaths> records;
    std::vector<StyleRef> styles;
};

// Numbers the shape's styles table by table, feeds its edges to the path builder and returns the laid-out records
ShapePaths buildShapePaths(const LyN::FIRe::Shape& shape);

}  // namespace LyN::FIRe::Tessellation
