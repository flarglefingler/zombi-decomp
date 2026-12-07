#pragma once

// GpuHandle: how a GPU object of the active backend crosses the host's interfaces (Platform.h, Renderer.h, the overlays)
// without the interface naming the backend's type. A handle is the backend's own pointer, opaque to everything above the
// backend; the tag makes a texture and a command buffer different types, so one cannot be passed for the other.
//
// What each backend keeps in `native` (docs/after-finishing/vulkan-backend.md 2.2, 3.9):
//   DeviceHandle         Metal: id<MTLDevice>
//   CommandBufferHandle  Metal: id<MTLCommandBuffer>, the frame's recording (the platform commits and presents it)
//   RenderPassHandle     Metal: MTLRenderPassDescriptor*, the frame's colour target as a pass (no depth)
//   TextureHandle        Metal: id<MTLTexture>, the finished frame's output texture (the overlays draw into it)
// Nothing in the original: a tool of the port (the exe's device is Direct3D 9's, one object that is never passed around as an
// opaque value).

namespace Host::Render {

template <class Tag>
struct GpuHandle {
    void* native = nullptr;

    explicit operator bool() const { return native != nullptr; }
    bool operator==(const GpuHandle& other) const { return native == other.native; }
    bool operator!=(const GpuHandle& other) const { return native != other.native; }
};

struct DeviceTag;
struct CommandBufferTag;
struct RenderPassTag;
struct TextureTag;

using DeviceHandle = GpuHandle<DeviceTag>;
using CommandBufferHandle = GpuHandle<CommandBufferTag>;
using RenderPassHandle = GpuHandle<RenderPassTag>;
using TextureHandle = GpuHandle<TextureTag>;

}  // namespace Host::Render
