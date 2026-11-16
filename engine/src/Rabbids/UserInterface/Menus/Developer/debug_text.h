#pragma once

#include <string>
#include <vector>

#include "Gear/Core/Types.h"

namespace Rabbids {

// DAT_10397C88: the printer the DLL's developer menus and debug displays draw their text with
// (vtable +0x18: this, x, y, 0, ARGB colour, 0, text). On Wii U it was the developer overlay's; on PC
// nothing in the DLL or the exe ever sets it, so retail draws none of it (docs/debug_features.md).
// With the developer features on, the host draws what was printed over the frame: x and y are
// fractions of the screen, the colour is ARGB. The lines of a frame are those printed between two
// beginFrame calls (the Universe's update); lastFrame is the complete previous frame.
struct DebugTextLine {
    f32 x = 0, y = 0;
    u32 argb = 0xFFFFFFFF;
    std::string text;
};

class DebugText {
public:
    // The pointer's null test: false unless ZD_DEBUG turned a developer feature on
    static bool available();
    static void print(f32 x, f32 y, u32 argb, const std::string& text);
    static void beginFrame();
    static const std::vector<DebugTextLine>& lastFrame();
};

}  // namespace Rabbids
