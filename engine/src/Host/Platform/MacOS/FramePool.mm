// Platform's frame pool on macOS (Platform.h, inFramePool): runs a body inside an autorelease pool, the way one window
// frame of App.mm runs its update and its render, for the offscreen loops that have no window around them
// (--front-end-play, the benchmark, the regression renders).
// Was: Render/Metal/frame_pool.mm.

#include "Platform/Platform.h"

#import <Foundation/Foundation.h>

namespace Host::Platform {

void inFramePool(const std::function<void()>& body) {
    @autoreleasepool {
        body();
    }
}

}  // namespace Host::Platform
