#include "Platform/Platform.h"

#import <Foundation/Foundation.h>

namespace Host::Platform {

void inFramePool(const std::function<void()>& body) {
    @autoreleasepool {
        body();
    }
}

}  // namespace Host::Platform
