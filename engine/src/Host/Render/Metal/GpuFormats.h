#pragma once

// The pixel formats of the render targets, as Metal's MTLPixelFormat: the Metal half of what Constants/GpuTypes.h held
// before the neutral renderer logic moved out of this folder (docs/after-finishing/vulkan-backend.md, step V2). A second
// backend has its own table of the same targets. Used by Device.mm and the passes that make a target or a pipeline,
// through RendererImpl.h.

#import <Metal/Metal.h>

namespace Host::Render {
namespace detail {

// The pixel formats of the render targets
constexpr MTLPixelFormat kAlbedoFormat = MTLPixelFormatRGBA8Unorm;
constexpr MTLPixelFormat kNormalFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kPrecompFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kLightParamsFormat = MTLPixelFormatRGBA8Unorm;
constexpr MTLPixelFormat kHdrFormat = MTLPixelFormatRGBA16Float;
constexpr MTLPixelFormat kPackedFormat = MTLPixelFormatRGB10A2Unorm;  // A2R10G10B10, colour / 4
constexpr MTLPixelFormat kLdrFormat = MTLPixelFormatRGBA8Unorm;  // A8R8G8B8 (bloom, DOF)

constexpr MTLPixelFormat kShadowFormat = MTLPixelFormatDepth32Float;

// The G-buffer's stencil (the D3D depth buffer's D24S8 stencil), a target of its own beside the
// depth: the G-buffer's draws mark it (DrawItem::stencil) and the texture projectors test it
constexpr MTLPixelFormat kStencilFormat = MTLPixelFormatStencil8;

}  // namespace detail
}  // namespace Host::Render
