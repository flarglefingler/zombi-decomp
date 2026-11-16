#include "Camera/display_interface.h"

#include "Camera/View.h"

namespace LyN::Camera {

void DisplayInterface::viewDisplaySet(u32 view, u32 value, u32 mask) {
    // 0x6D8FE0: a view below 4 (0x615560)
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr) v->displayFlags = (v->displayFlags & ~mask) | value;
}

void DisplayInterface::viewDisplay2Set(u32 view, u32 value, u32 mask) {
    // 0x6D9030
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr)
        v->displayFlags2 = (v->displayFlags2 & ~mask) | value;
}

void DisplayInterface::viewDisplayOnSet(u32 view, bool on) {
    // 0x6D8F80
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr) v->displayOn = on;
}

size_t windowView() {
    for (size_t i = 0; i < kViewCount; i++) {
        const View* v = view(i);
        if (v->hasCamera && v->displayFlags != 0xFFFFFFFFu && (v->displayFlags & 0x100)) return i;
    }

    return 0;
}

}  // namespace LyN::Camera
