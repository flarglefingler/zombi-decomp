#include "Platform/Platform.h"

#import <AppKit/AppKit.h>

namespace Host::Platform {

f32 windowBackingScale() {
    NSWindow* window = NSApp.windows.firstObject;
    return window ? f32(window.backingScaleFactor) : 1.0f;
}

}  // namespace Host::Platform
