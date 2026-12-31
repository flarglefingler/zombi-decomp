// The window's swapchain (Swapchain.h).
#include "Render/Vulkan/Swapchain.h"

#include <algorithm>

namespace Host::Render::Vulkan {

bool Swapchain::create(Context& context, u32 width, u32 height, bool vsync) {
    const FunctionTable& calls = context.functions;
    VkSurfaceCapabilitiesKHR capabilities{};
    if (calls.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context.physicalDevice, context.surface, &capabilities) !=
        VK_SUCCESS)
        return false;
    u32 formatCount = 0;
    calls.vkGetPhysicalDeviceSurfaceFormatsKHR(context.physicalDevice, context.surface, &formatCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    calls.vkGetPhysicalDeviceSurfaceFormatsKHR(context.physicalDevice, context.surface, &formatCount, formats.data());
    VkSurfaceFormatKHR chosen{};
    bool found = false;
    for (const VkSurfaceFormatKHR& candidate : formats) {
        if (candidate.format == VK_FORMAT_B8G8R8A8_UNORM && candidate.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = candidate;
            found = true;
        }
    }
    if (!found) return false;  // every desktop driver has it; the backend does not guess another
    format = chosen.format;

    extent = capabilities.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {
        extent.width = std::clamp(width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }
    if (!extent.width || !extent.height) return false;
    u32 imageCount = std::max<u32>(capabilities.minImageCount + 1, 3);  // a frame in flight each
    if (capabilities.maxImageCount > 0) imageCount = std::min(imageCount, capabilities.maxImageCount);

    VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = context.surface;
    info.minImageCount = imageCount;
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
#ifdef ZD_VR
    info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;  // the headset view copies its picture into the window
#endif
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = capabilities.currentTransform;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // the one mode every driver has
    if (!vsync) {
        u32 modeCount = 0;
        calls.vkGetPhysicalDeviceSurfacePresentModesKHR(context.physicalDevice, context.surface, &modeCount, nullptr);
        std::vector<VkPresentModeKHR> modes(modeCount);
        calls.vkGetPhysicalDeviceSurfacePresentModesKHR(context.physicalDevice, context.surface, &modeCount,
                                                        modes.data());
        for (VkPresentModeKHR mode : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
            if (std::find(modes.begin(), modes.end(), mode) != modes.end()) {
                info.presentMode = mode;
                break;
            }
        }
    }
    presentMode = info.presentMode;
    // A swapchain being replaced: its images and semaphores go once the new one exists, its handle is the new one's `old`
    const VkSwapchainKHR oldSwapchain = swapchain;
    std::vector<VkImageView> oldViews;
    std::vector<VkSemaphore> oldSemaphores;
    oldViews.swap(views);
    oldSemaphores.swap(renderFinished);
    images.clear();
    swapchain = VK_NULL_HANDLE;
    info.clipped = VK_TRUE;
    info.oldSwapchain = oldSwapchain;
    const VkResult created = calls.vkCreateSwapchainKHR(context.device, &info, nullptr, &swapchain);
    for (VkSemaphore semaphore : oldSemaphores) calls.vkDestroySemaphore(context.device, semaphore, nullptr);
    for (VkImageView view : oldViews) calls.vkDestroyImageView(context.device, view, nullptr);
    if (oldSwapchain) calls.vkDestroySwapchainKHR(context.device, oldSwapchain, nullptr);
    if (created != VK_SUCCESS) {
        swapchain = VK_NULL_HANDLE;
        return false;
    }

    calls.vkGetSwapchainImagesKHR(context.device, swapchain, &imageCount, nullptr);
    images.resize(imageCount);
    calls.vkGetSwapchainImagesKHR(context.device, swapchain, &imageCount, images.data());
    for (VkImage image : images) {
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageView imageView = VK_NULL_HANDLE;
        if (calls.vkCreateImageView(context.device, &view, nullptr, &imageView) != VK_SUCCESS) return false;
        views.push_back(imageView);
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore semaphore = VK_NULL_HANDLE;
        calls.vkCreateSemaphore(context.device, &semaphoreInfo, nullptr, &semaphore);
        renderFinished.push_back(semaphore);
    }
    return true;
}

void Swapchain::destroy(Context& context) {
    const FunctionTable& calls = context.functions;
    for (VkSemaphore semaphore : renderFinished) calls.vkDestroySemaphore(context.device, semaphore, nullptr);
    for (VkImageView view : views) calls.vkDestroyImageView(context.device, view, nullptr);
    renderFinished.clear();
    views.clear();
    images.clear();
    if (swapchain) calls.vkDestroySwapchainKHR(context.device, swapchain, nullptr);
    swapchain = VK_NULL_HANDLE;
}

int Swapchain::acquire(Context& context, VkSemaphore imageAvailable, u32& index, u64 timeoutNanoseconds) {
    const VkResult result = context.functions.vkAcquireNextImageKHR(context.device, swapchain, timeoutNanoseconds,
                                                                    imageAvailable, VK_NULL_HANDLE, &index);
    if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) return 0;
    return result == VK_ERROR_OUT_OF_DATE_KHR ? 1 : -1;
}

int Swapchain::present(Context& context, u32 index) {
    VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &renderFinished[index];
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain;
    info.pImageIndices = &index;
    const VkResult result = context.functions.vkQueuePresentKHR(context.queue, &info);
    if (result == VK_SUCCESS) return 0;
    return result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR ? 1 : -1;
}

}  // namespace Host::Render::Vulkan
