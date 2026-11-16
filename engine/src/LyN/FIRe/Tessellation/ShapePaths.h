#pragma once

#include <vector>

#include "FIRe/Swf/SwfShape.h"
#include "FIRe/Tessellation/Segments.h"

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

ShapePaths buildShapePaths(const LyN::FIRe::Shape& shape);

}  // namespace LyN::FIRe::Tessellation
