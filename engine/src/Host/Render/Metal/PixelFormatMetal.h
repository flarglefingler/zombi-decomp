#pragma once

#import <Metal/Metal.h>

#include "Render/PixelFormat.h"

// PixelFormatMetal: Metal's side of PixelFormat (Render/PixelFormat.h): the backend-neutral format the renderer's interface
// names, as the MTLPixelFormat the renderer's targets, pipelines and the window's layer are made with. The numbers are
// MTLPixelFormat's own, 80 (BGRA8Unorm) and 252 (Depth32Float), which the interface carried before the enum.

namespace Host::Render {

inline MTLPixelFormat metalPixelFormat(PixelFormat format) {
    switch (format) {
        case PixelFormat::Bgra8Unorm:
            return MTLPixelFormatBGRA8Unorm;
        case PixelFormat::Depth32Float:
            return MTLPixelFormatDepth32Float;
    }

    return MTLPixelFormatInvalid;
}

}  // namespace Host::Render
