#pragma once

#import <Metal/Metal.h>

namespace Host::Platform {

// The window's command queue (App.mm), nil without a window. The VR eyes are drawn on it too: Metal orders the use of the
// renderer's targets within one queue only
id<MTLCommandQueue> windowQueue();

}  // namespace Host::Platform
