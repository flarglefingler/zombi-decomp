#include "Platform/FramePool.h"

#import <Foundation/Foundation.h>

namespace Host::Render {

void inFramePool(const std::function<void()>& body) {
    @autoreleasepool {
        body();
    }
}

}  // namespace Host::Render
