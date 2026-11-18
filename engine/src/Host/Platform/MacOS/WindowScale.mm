// Platform's window scale on macOS (Platform.h, windowBackingScale): the live window's pixels per point, from AppKit
// (2 on a Retina screen, 1 when there is no window: an offscreen render). The status overlay sizes its text by it.
// Was: the one AppKit call of Overlay/status_overlay_draw.mm.

#include "Platform/Platform.h"

#import <AppKit/AppKit.h>

namespace Host::Platform {

f32 windowBackingScale() {
    NSWindow* window = NSApp.windows.firstObject;
    return window ? f32(window.backingScaleFactor) : 1.0f;
}

}  // namespace Host::Platform
