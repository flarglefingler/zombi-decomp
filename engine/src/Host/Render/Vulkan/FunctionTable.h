#pragma once

// The Vulkan entry points the renderer calls, as one table of function pointers per level (global, instance, device),
// filled from the loader's vkGetInstanceProcAddr that SDL3 hands out (SDL_Vulkan_GetVkGetInstanceProcAddr). Nothing links
// the Vulkan loader: a Windows or Linux build needs only the headers, and the loader is found at run time, as the game
// finds a driver. The list is the one place a new call is added: a name in kGlobalFunctions, kInstanceFunctions or
// kDeviceFunctions below gives the member `vkName` and its loading.
// docs/after-finishing/vulkan-backend.md, 3.7 (why a table and not the loader's prototypes).
//
// The device functions are the Vulkan 1.3 core ones (dynamic rendering, synchronization2: the backend asks for a 1.3
// device, docs/after-finishing/vulkan-backend.md 3.1).

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

namespace Host::Render::Vulkan {

// X(name): the global functions, loaded with a null instance
#define ZD_VK_GLOBAL_FUNCTIONS(X)                                                                                      \
    X(CreateInstance)                                                                                                  \
    X(EnumerateInstanceExtensionProperties)                                                                            \
    X(EnumerateInstanceLayerProperties)                                                                                \
    X(EnumerateInstanceVersion)

// X(name): loaded with the instance
#define ZD_VK_INSTANCE_FUNCTIONS(X)                                                                                    \
    X(DestroyInstance)                                                                                                 \
    X(EnumeratePhysicalDevices)                                                                                        \
    X(GetPhysicalDeviceProperties2)                                                                                    \
    X(GetPhysicalDeviceFeatures2)                                                                                      \
    X(GetPhysicalDeviceQueueFamilyProperties)                                                                          \
    X(GetPhysicalDeviceMemoryProperties)                                                                               \
    X(GetPhysicalDeviceFormatProperties)                                                                               \
    X(EnumerateDeviceExtensionProperties)                                                                              \
    X(CreateDevice)                                                                                                    \
    X(GetDeviceProcAddr)

// X(name): loaded with the instance when the window system's surface extensions are on (a run without a window has none)
#define ZD_VK_SURFACE_FUNCTIONS(X)                                                                                     \
    X(DestroySurfaceKHR)                                                                                               \
    X(GetPhysicalDeviceSurfaceSupportKHR)                                                                              \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR)                                                                         \
    X(GetPhysicalDeviceSurfaceFormatsKHR)                                                                              \
    X(GetPhysicalDeviceSurfacePresentModesKHR)

// X(name): loaded with the device (vkGetDeviceProcAddr: no loader trampoline)
#define ZD_VK_DEVICE_FUNCTIONS(X)                                                                                      \
    X(DestroyDevice)                                                                                                   \
    X(GetDeviceQueue)                                                                                                  \
    X(DeviceWaitIdle)                                                                                                  \
    X(QueueWaitIdle)                                                                                                   \
    X(QueueSubmit2)                                                                                                    \
    X(CreateImage)                                                                                                     \
    X(DestroyImage)                                                                                                    \
    X(GetImageMemoryRequirements)                                                                                      \
    X(BindImageMemory)                                                                                                 \
    X(CreateImageView)                                                                                                 \
    X(DestroyImageView)                                                                                                \
    X(CreateBuffer)                                                                                                    \
    X(DestroyBuffer)                                                                                                   \
    X(GetBufferMemoryRequirements)                                                                                     \
    X(BindBufferMemory)                                                                                                \
    X(AllocateMemory)                                                                                                  \
    X(FreeMemory)                                                                                                      \
    X(MapMemory)                                                                                                       \
    X(UnmapMemory)                                                                                                     \
    X(FlushMappedMemoryRanges)                                                                                         \
    X(InvalidateMappedMemoryRanges)                                                                                    \
    X(CreateSampler)                                                                                                   \
    X(DestroySampler)                                                                                                  \
    X(CreateShaderModule)                                                                                              \
    X(DestroyShaderModule)                                                                                             \
    X(CreateDescriptorSetLayout)                                                                                       \
    X(DestroyDescriptorSetLayout)                                                                                      \
    X(CreatePipelineLayout)                                                                                            \
    X(DestroyPipelineLayout)                                                                                           \
    X(CreateGraphicsPipelines)                                                                                         \
    X(CreateComputePipelines)                                                                                          \
    X(DestroyPipeline)                                                                                                 \
    X(CreatePipelineCache)                                                                                             \
    X(DestroyPipelineCache)                                                                                            \
    X(GetPipelineCacheData)                                                                                            \
    X(CreateDescriptorPool)                                                                                            \
    X(DestroyDescriptorPool)                                                                                           \
    X(ResetDescriptorPool)                                                                                             \
    X(AllocateDescriptorSets)                                                                                          \
    X(UpdateDescriptorSets)                                                                                            \
    X(CreateCommandPool)                                                                                               \
    X(DestroyCommandPool)                                                                                              \
    X(ResetCommandPool)                                                                                                \
    X(AllocateCommandBuffers)                                                                                          \
    X(BeginCommandBuffer)                                                                                              \
    X(EndCommandBuffer)                                                                                                \
    X(CreateSemaphore)                                                                                                 \
    X(DestroySemaphore)                                                                                                \
    X(CreateFence)                                                                                                     \
    X(DestroyFence)                                                                                                    \
    X(WaitForFences)                                                                                                   \
    X(ResetFences)                                                                                                     \
    X(CmdPipelineBarrier2)                                                                                             \
    X(CmdBeginRendering)                                                                                               \
    X(CmdEndRendering)                                                                                                 \
    X(CmdBindPipeline)                                                                                                 \
    X(CmdBindDescriptorSets)                                                                                           \
    X(CmdBindVertexBuffers)                                                                                            \
    X(CmdBindIndexBuffer)                                                                                              \
    X(CmdSetViewport)                                                                                                  \
    X(CmdSetScissor)                                                                                                   \
    X(CmdSetCullMode)                                                                                                  \
    X(CmdSetFrontFace)                                                                                                 \
    X(CmdSetDepthTestEnable)                                                                                           \
    X(CmdSetDepthWriteEnable)                                                                                          \
    X(CmdSetDepthCompareOp)                                                                                            \
    X(CmdSetDepthBiasEnable)                                                                                           \
    X(CmdSetDepthBias)                                                                                                 \
    X(CmdSetStencilTestEnable)                                                                                         \
    X(CmdSetStencilOp)                                                                                                 \
    X(CmdSetStencilCompareMask)                                                                                        \
    X(CmdSetStencilWriteMask)                                                                                          \
    X(CmdSetStencilReference)                                                                                          \
    X(CmdSetBlendConstants)                                                                                            \
    X(CmdDraw)                                                                                                         \
    X(CmdDrawIndexed)                                                                                                  \
    X(CmdDispatch)                                                                                                     \
    X(CmdCopyBuffer)                                                                                                   \
    X(CmdCopyBufferToImage)                                                                                            \
    X(CmdCopyImageToBuffer)                                                                                            \
    X(CmdCopyImage)                                                                                                    \
    X(CmdClearColorImage)

// X(name): loaded with the device when VK_KHR_swapchain is on (a run without a window has no swapchain)
#define ZD_VK_SWAPCHAIN_FUNCTIONS(X)                                                                                   \
    X(QueuePresentKHR)                                                                                                 \
    X(CreateSwapchainKHR)                                                                                              \
    X(DestroySwapchainKHR)                                                                                             \
    X(GetSwapchainImagesKHR)                                                                                           \
    X(AcquireNextImageKHR)

// The table: one member per name, `FunctionTable::vkCreateImage` and so on. Not copyable by accident: one per device.
struct FunctionTable {
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
#define ZD_VK_MEMBER(name) PFN_vk##name vk##name = nullptr;
    ZD_VK_GLOBAL_FUNCTIONS(ZD_VK_MEMBER)
    ZD_VK_INSTANCE_FUNCTIONS(ZD_VK_MEMBER)
    ZD_VK_SURFACE_FUNCTIONS(ZD_VK_MEMBER)
    ZD_VK_DEVICE_FUNCTIONS(ZD_VK_MEMBER)
    ZD_VK_SWAPCHAIN_FUNCTIONS(ZD_VK_MEMBER)
#undef ZD_VK_MEMBER
    // The instance extension's debug names, when the extension is on (null otherwise)
    PFN_vkCreateDebugUtilsMessengerEXT vkCreateDebugUtilsMessengerEXT = nullptr;
    PFN_vkDestroyDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT = nullptr;

    // Loads the global functions from the loader's vkGetInstanceProcAddr; false when one is missing
    bool loadGlobal(PFN_vkGetInstanceProcAddr getInstanceProcAddr);

    // Loads the instance functions (and the debug messenger's when its extension is on)
    bool loadInstance(VkInstance instance, bool debugUtils);

    // Loads the device functions through vkGetDeviceProcAddr; false (with `missing` naming the first) when one is missing
    bool loadDevice(VkInstance instance, VkDevice device, const char** missing);
};

}  // namespace Host::Render::Vulkan
