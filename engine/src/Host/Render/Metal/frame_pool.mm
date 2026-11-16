#include "Render/frame_pool.h"

#import <Foundation/Foundation.h>

namespace render {

void inFramePool(const std::function<void()>& body) {
    @autoreleasepool {
        body();
    }
}

}  // namespace render
