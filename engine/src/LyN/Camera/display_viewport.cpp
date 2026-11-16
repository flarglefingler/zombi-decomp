#include "Camera/display_viewport.h"

#include <cmath>

namespace LyN::K3D {

f32 ratioAspect(u32 ratio) {
    switch (ratio) {  // 0x48D240
        case 0:
            return 0.0f;
        case 1:
            return 1.3333333f;
        case 2:
            return 2.4f;
        case 3:
            return 1.7777778f;
        case 4:
            return 1.6f;
        case 5:
            return 1.25f;
        case 6:
            return 1.0f;
        case 7:
            return 1.5f;
        default:
            return -1.0f;
    }
}

Viewport displayViewport(u32 ratio, u32 windowWidth, u32 windowHeight) {
    // 0x48D2D0, in single precision with x87's round to nearest even (std::nearbyint)
    Viewport v{0, 0, windowWidth, windowHeight};
    if (ratio == 0) return v;
    const f32 aspect = ratioAspect(ratio);
    const i32 w = i32(windowWidth), h = i32(windowHeight);
    const f32 fitHeight = f32(w) / aspect;  // the height the window's width gives at that aspect

    if (fitHeight < f32(h)) {               // taller than the ratio: bars above and below
        v.y = u32(std::nearbyint((f32(h - i32(fitHeight)) + 1.0f) * 0.5f));
        v.height = u32(std::nearbyint(fitHeight + 0.5f));
    }

    const f32 fitWidth = f32(h) * aspect;
    if (fitWidth < f32(w)) {  // wider: bars at the sides
        v.height = windowHeight;
        v.x = u32(std::nearbyint((f32(w - i32(fitWidth)) + 1.0f) * 0.5f));
        v.width = u32(std::nearbyint(fitWidth + 0.5f));
    }

    return v;
}

}  // namespace LyN::K3D
