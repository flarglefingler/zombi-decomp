#include "Render/Vulkan/Passes/Runtime.h"

using namespace Host::Render::Vulkan;
namespace {
VkImageAspectFlags copyAspect(const Image& im) {
    return im.aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
}
}  // namespace
void MTLBlitCommandEncoder::copyFromTexture(id<MTLTexture> src, id<MTLTexture> dst) {
    auto& r = runtime();
    r.pause();
    r.hold(src);
    r.hold(dst);
    src->upload();
    auto& from = src->image;
    auto& to = dst->image;
    r.tracker.use(from.image, ImageUse::TransferSource);
    r.tracker.use(to.image, ImageUse::TransferDestination);
    r.flush();
    VkImageCopy region{};
    region.srcSubresource = {copyAspect(from), 0, 0, 1};
    region.dstSubresource = {copyAspect(to), 0, 0, 1};
    region.extent = {std::min(from.width, to.width), std::min(from.height, to.height), 1};
    r.vk().vkCmdCopyImage(r.cmd(), from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.image,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    ++r.counts.blitPasses;
}
void MTLBlitCommandEncoder::copyFromTexture(id<MTLTexture> src, u32 layer, u32 mip, VkOffset3D origin, MTLSize size,
                                            id<MTLBuffer> dst, size_t offset, size_t, size_t) {
    auto& r = runtime();
    r.pause();
    r.hold(src);
    r.hold(dst);
    src->upload();
    auto& im = src->image;
    r.tracker.use(im.image, ImageUse::TransferSource);
    r.tracker.useBuffer(dst->allocation.buffer, BufferUse::TransferDestination);
    r.flush();
    VkBufferImageCopy region{};
    region.bufferOffset = offset;
    region.imageSubresource = {copyAspect(im), mip, layer, 1};
    region.imageOffset = origin;
    region.imageExtent = {u32(size.width), u32(size.height), u32(size.depth)};
    r.vk().vkCmdCopyImageToBuffer(r.cmd(), im.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->allocation.buffer, 1,
                                  &region);
    ++r.counts.blitPasses;
}
void MTLBlitCommandEncoder::fillBuffer(id<MTLBuffer> b, size_t size, u32 value) {
    auto& r = runtime();
    r.pause();
    r.hold(b);
    r.tracker.useBuffer(b->allocation.buffer, BufferUse::TransferDestination);
    r.flush();
    r.vk().vkCmdFillBuffer(r.cmd(), b->allocation.buffer, 0, size, value);
}
