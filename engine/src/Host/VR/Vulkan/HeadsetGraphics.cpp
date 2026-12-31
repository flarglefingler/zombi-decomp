#include "VR/HeadsetGraphics.h"

#include <algorithm>
#include <array>
#include <sstream>

#include "Render/Vulkan/Passes/Presentation.h"
#include "Render/Vulkan/Passes/Runtime.h"

#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr_platform.h>

namespace Host::VR {
namespace {

namespace vk = Render::Vulkan;

constexpr size_t kPasses = 24;  // more than two frames make

template <class Function>
Function functionOf(XrInstance instance, const char* name) {
    Function function = nullptr;
    if (XR_FAILED(xrGetInstanceProcAddr(instance, name, reinterpret_cast<PFN_xrVoidFunction*>(&function))))
        LOG_ERROR("vr: the runtime has no %s", name);
    return function;
}

// The extensions the runtime names in one string, apart by spaces
std::vector<std::string> extensionsOf(XrInstance instance, XrSystemId system, const char* name) {
    const auto list = functionOf<PFN_xrGetVulkanInstanceExtensionsKHR>(instance, name);
    u32 size = 0;
    if (!list || XR_FAILED(list(instance, system, 0, &size, nullptr))) return {};
    std::string text(size, '\0');
    if (XR_FAILED(list(instance, system, size, &size, text.data()))) return {};
    std::istringstream words(text.c_str());
    std::vector<std::string> names;
    for (std::string word; words >> word;) names.push_back(word);
    return names;
}

VkPhysicalDevice physicalDeviceOf(XrInstance instance, XrSystemId system, VkInstance vulkan) {
    const auto choose = functionOf<PFN_xrGetVulkanGraphicsDeviceKHR>(instance, "xrGetVulkanGraphicsDeviceKHR");
    VkPhysicalDevice device = VK_NULL_HANDLE;
    if (choose && XR_FAILED(choose(instance, system, vulkan, &device))) device = VK_NULL_HANDLE;
    return device;
}

id<MTLTexture> textureOf(const EyeImage& image) { return id<MTLTexture>::borrow(image.texture.native); }

MTLCommandBuffer& bufferOf(Render::CommandBufferHandle commands) {
    return *static_cast<MTLCommandBuffer*>(commands.native);
}

// `from`, whole, to (x, 0) of an image of any 8-bit format of the same order: the bits as they are
void copyTo(id<MTLTexture> from, VkImage to, u32 x, u32 width, u32 height) {
    vk::Runtime& r = vk::runtime();
    r.pause();
    r.hold(from);
    r.tracker.use(from->image.image, vk::ImageUse::TransferSource);
    r.tracker.use(to, vk::ImageUse::TransferDestination);
    r.flush();
    VkImageCopy region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstOffset.x = i32(x);
    region.extent = {width, height, 1};
    r.vk().vkCmdCopyImage(r.cmd(), from->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to,
                          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
}

}  // namespace

struct HeadsetGraphics::Impl {
    std::vector<id<MTLTexture>> images;
    std::vector<VkImage> runtimeImages;  // known to the tracker
    std::array<MTLRenderPassDescriptor, kPasses> passes;
    size_t nextPass = 0;
    id<MTLCommandBuffer> commands;
    VkFormat drawnAs = VK_FORMAT_B8G8R8A8_UNORM;  // the eyes' images: the runtime's format without its sRGB
    std::unique_ptr<EyeOverlay> overlay;
    u32 slots[2] = {};  // of the last two frames committed
    u32 committed = 0;
    f64 timesTaken = 0;  // of the renderer's totals (milliseconds, frames)
    u64 framesTaken = 0;

    EyeImage make(VkFormat format, u32 width, u32 height, bool mipmapped) {
        auto descriptor = MTLTextureDescriptor::texture2DDescriptorWithPixelFormat(format, width, height, mipmapped);
        for (u32 side = std::max(width, height); mipmapped && side > 1; side /= 2) ++descriptor.mipmapLevelCount;
        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        images.push_back(vk::runtime().device->newTextureWithDescriptor(descriptor));
        return {{images.back().raw()}, width, height};
    }

    MTLRenderPassDescriptor& passInto(const EyeImage& image, VkAttachmentLoadOp load) {
        MTLRenderPassDescriptor& pass = passes[nextPass++ % kPasses];
        pass = {};
        pass.colorAttachments[0].texture = textureOf(image);
        pass.colorAttachments[0].loadAction = load;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
        return pass;
    }
};

HeadsetGraphics::HeadsetGraphics() : impl_(std::make_unique<Impl>()) {}

HeadsetGraphics::~HeadsetGraphics() {
    for (VkImage image : impl_->runtimeImages) vk::runtime().tracker.removeImage(image);
}

const char* HeadsetGraphics::extension() { return XR_KHR_VULKAN_ENABLE_EXTENSION_NAME; }

bool HeadsetGraphics::prepare(XrInstance instance, XrSystemId system) {
    vk::DeviceRequest request;
    request.instanceExtensions = extensionsOf(instance, system, "xrGetVulkanInstanceExtensionsKHR");
    request.deviceExtensions = extensionsOf(instance, system, "xrGetVulkanDeviceExtensionsKHR");
    for (const auto* names : {&request.instanceExtensions, &request.deviceExtensions})
        for (const std::string& name : *names) LOG_INFO("vr: the runtime asks for %s", name.c_str());
    request.physicalDevice = [instance, system](VkInstance vulkan) {
        return physicalDeviceOf(instance, system, vulkan);
    };
    vk::requestDevice(std::move(request));
    return true;
}

bool HeadsetGraphics::ready() const { return bool(vk::runtime().device); }

XrResult HeadsetGraphics::createSession(XrInstance instance, XrSystemId system, XrSession& session) {
    const auto requirementsOf =
        functionOf<PFN_xrGetVulkanGraphicsRequirementsKHR>(instance, "xrGetVulkanGraphicsRequirementsKHR");
    if (!requirementsOf) return XR_ERROR_FUNCTION_UNSUPPORTED;
    XrGraphicsRequirementsVulkanKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    if (const XrResult result = requirementsOf(instance, system, &requirements); XR_FAILED(result)) return result;

    const vk::Context& context = vk::runtime().context;
    const u32 used = context.report.negotiatedVersion;
    const XrVersion version = XR_MAKE_VERSION(VK_API_VERSION_MAJOR(used), VK_API_VERSION_MINOR(used), 0);
    if (version < requirements.minApiVersionSupported || version > requirements.maxApiVersionSupported)
        LOG_WARN("vr: Vulkan 1.%u is outside what the runtime was tested with (1.%u to 1.%u)",
                 VK_API_VERSION_MINOR(used), u32(XR_VERSION_MINOR(requirements.minApiVersionSupported)),
                 u32(XR_VERSION_MINOR(requirements.maxApiVersionSupported)));
    if (physicalDeviceOf(instance, system, context.instance) != context.physicalDevice)
        LOG_WARN("vr: the runtime asks for another GPU than the renderer's");

    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    binding.instance = context.instance;
    binding.physicalDevice = context.physicalDevice;
    binding.device = context.device;
    binding.queueFamilyIndex = context.queueFamily;
    binding.queueIndex = 0;
    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO};
    info.next = &binding;
    info.systemId = system;
    return xrCreateSession(instance, &info, &session);
}

bool HeadsetGraphics::chooseFormat(const std::vector<i64>& offered, i64& format) {
    constexpr std::pair<VkFormat, VkFormat> kFormats[] = {{VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_B8G8R8A8_UNORM},
                                                          {VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_R8G8B8A8_UNORM}};
    for (const auto& [encoded, plain] : kFormats) {
        if (std::ranges::find(offered, i64(encoded)) == offered.end()) continue;
        format = encoded;
        impl_->drawnAs = plain;
        return true;
    }

    return false;
}

XrSwapchainUsageFlags HeadsetGraphics::swapchainUsage() {
    return XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
}

// One image to draw into for all of the runtime's: a view of an sRGB image as a plain one is not every runtime's to give, a
// copy of its bits is
bool HeadsetGraphics::swapchainImages(XrSwapchain swapchain, u32 width, u32 height, std::vector<EyeImage>& images) {
    u32 count = 0;
    xrEnumerateSwapchainImages(swapchain, 0, &count, nullptr);
    std::vector<XrSwapchainImageVulkanKHR> given(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
    if (XR_FAILED(xrEnumerateSwapchainImages(swapchain, count, &count,
                                             reinterpret_cast<XrSwapchainImageBaseHeader*>(given.data()))))
        return false;
    EyeImage drawn = impl_->make(impl_->drawnAs, width, height, false);
    for (const XrSwapchainImageVulkanKHR& image : given) {
        vk::runtime().tracker.addImage(image.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1);
        impl_->runtimeImages.push_back(image.image);
        drawn.runtimeImage = u64(image.image);
        images.push_back(drawn);
    }

    return true;
}

EyeImage HeadsetGraphics::makeImage(u32 width, u32 height, bool mipmapped) {
    return impl_->make(VK_FORMAT_B8G8R8A8_UNORM, width, height, mipmapped);
}

void HeadsetGraphics::drop(EyeImage& image) {
    if (image.runtimeImage) {
        vk::runtime().tracker.removeImage(VkImage(image.runtimeImage));
        std::erase(impl_->runtimeImages, VkImage(image.runtimeImage));
    }

    std::erase_if(impl_->images, [&](const id<MTLTexture>& kept) { return kept.raw() == image.texture.native; });
    image = {};
}

Render::CommandBufferHandle HeadsetGraphics::begin() {
    impl_->commands = vk::runtime().device->newCommandQueue()->commandBuffer();
    return {impl_->commands.raw()};
}

void HeadsetGraphics::commit(Render::CommandBufferHandle commands, const std::vector<EyeImage>& drawn) {
    vk::Runtime& r = vk::runtime();
    for (const EyeImage& image : drawn) {
        const VkImage to = VkImage(image.runtimeImage);
        r.tracker.invalidateImage(to, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
        copyTo(textureOf(image), to, 0, image.width, image.height);
        // As the runtime takes it back (XR_KHR_vulkan_enable)
        r.tracker.use(to, vk::ImageUse::ColorAttachment);
    }

    impl_->slots[impl_->committed++ % 2] = r.frame->index;
    bufferOf(commands).commit();
    impl_->commands = nil;
}

Platform::FrameTarget HeadsetGraphics::target(Render::CommandBufferHandle commands, const EyeImage& image) {
    Platform::FrameTarget target;
    target.commandBuffer = commands;
    target.pass = {&impl_->passInto(image, MTLLoadActionDontCare)};
    target.width = image.width;
    target.height = image.height;
    return target;
}

void HeadsetGraphics::clear(Render::CommandBufferHandle commands, const EyeImage& image) {
    bufferOf(commands).renderCommandEncoderWithDescriptor(impl_->passInto(image, MTLLoadActionClear))->endEncoding();
}

void HeadsetGraphics::makeMipmaps(Render::CommandBufferHandle commands, const EyeImage& image) {
    bufferOf(commands).blitCommandEncoder()->generateMipmapsForTexture(textureOf(image));
}

void HeadsetGraphics::copy(Render::CommandBufferHandle, const EyeImage& from, const Platform::FrameTarget& to, u32 x) {
    const auto& pass = *static_cast<const MTLRenderPassDescriptor*>(to.pass.native);
    if (x >= to.width) return;
    copyTo(textureOf(from), pass.colorAttachments[0].texture->image.image, x, std::min(from.width, to.width - x),
           std::min(from.height, to.height));
}

void HeadsetGraphics::overlay(Render::CommandBufferHandle commands, const EyeImage& image, void* depth,
                              const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame) {
    if (!impl_->overlay) impl_->overlay = EyeOverlay::create({vk::runtime().device.raw()});
    if (impl_->overlay) impl_->overlay->draw(commands, image.texture, depth, viewProjection, eye, frame);
}

void HeadsetGraphics::waitForRoom() {
    if (impl_->committed < 2) return;
    vk::Frames& frames = vk::runtime().frames;
    frames.wait(frames.at(impl_->slots[impl_->committed % 2]));  // the one before the last
}

void HeadsetGraphics::waitIdle() {
    if (vk::runtime().context.device) vk::runtime().frames.waitIdle();
}

// The renderer times every frame of its own accord
void HeadsetGraphics::measure(Render::CommandBufferHandle) {}

GpuTimes HeadsetGraphics::takeTimes() {
    const vk::Runtime& r = vk::runtime();
    GpuTimes times;
    times.frames = u32(r.gpuCount - impl_->framesTaken);
    times.seconds = (r.gpuTotal - impl_->timesTaken) * 1e-3;
    times.last = times.frames ? f32(times.seconds / times.frames) : 0.0f;
    impl_->framesTaken = r.gpuCount;
    impl_->timesTaken = r.gpuTotal;
    return times;
}

}  // namespace Host::VR
