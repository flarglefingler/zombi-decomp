#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Render/Vulkan/FunctionTable.h"

// Context: the Vulkan instance, the physical device that is picked, the logical device with its one queue, the debug
// messenger of the validation layer, and the report of what the driver is and supports.
//
// The window's glue is not here: what SDL3 (or a Windows or Linux window) provides crosses as ContextOptions, so this
// file names no SDL. docs/after-finishing/vulkan-backend.md, 3.1 (the version and the features asked for) and 3.9 (the
// window and the surface).

namespace Host::Render::Vulkan {

struct ContextOptions {
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    std::vector<std::string> instanceExtensions;  // the window system's (SDL_Vulkan_GetInstanceExtensions)
    // Makes the window's surface on the instance (SDL_Vulkan_CreateSurface); null: a device without a surface
    std::function<VkSurfaceKHR(VkInstance)> createSurface;
    // What a headset's runtime asks of the device, where the driver has it (VR/Vulkan/HeadsetGraphics.cpp)
    std::vector<std::string> deviceExtensions;
    std::function<VkPhysicalDevice(VkInstance)> preferredDevice;  // taken when it is a compatible one
    bool presentation = false; // SDL creates the window after the renderer
    bool validation = false;  // VK_LAYER_KHRONOS_validation and the debug messenger, when installed
    std::string applicationName = "ZOMBI";
};

// What the driver is and what it can do, the answers the backend's choices rest on (printed by the spike)
struct DeviceReport {
    std::string name;
    std::string driverName;
    std::string driverInfo;
    u32 vendorId = 0;
    u32 negotiatedVersion = 0;  // API in use by the renderer and allocator
    u32 instanceVersion = 0;
    u32 apiVersion = 0;  // the device's
    VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    VkDriverId driverId = VkDriverId(0);
    bool portabilitySubset = false;  // VK_KHR_portability_subset: a layered driver (MoltenVK, KosmicKrisp)
    bool dynamicRendering = false;
    bool dynamicRenderingLocalRead = false;
    bool synchronization2 = false;
    bool timelineSemaphore = false;
    bool subgroupSizeControl = false;
    bool computeFullSubgroups = false;
    u32 subgroupSize = 0, minSubgroupSize = 0, maxSubgroupSize = 0;
    u32 maxSamplers = 0;  // maxPerStageDescriptorSamplers
    u32 maxBoundDescriptorSets = 0;
    u32 maxMemoryAllocationCount = 0;
    bool textureCompressionBC = false;
    bool samplerAnisotropy = false;
    bool shaderFloat16 = false;  // the device has it; the backend switches it on when it does (it is optional)
    bool memoryBudget = false;  // VK_EXT_memory_budget is on (VMA's heap budgets, the resource statistics)
    VkShaderStageFlags requiredSubgroupSizeStages = 0;  // the stages a pipeline may ask a subgroup size for
    u32 deviceId = 0;
    u32 driverVersion = 0;
    u8 pipelineCacheUuid[VK_UUID_SIZE] = {};  // what a persisted pipeline cache is keyed by (Pipeline/PipelineCache.h)
    bool depthStencil32 = false;  // D32_SFLOAT_S8_UINT as an attachment
    bool depthStencil24 = false;  // D24_UNORM_S8_UINT as an attachment (Apple GPUs have none)
    // Whether a compute pipeline may ask for a subgroup of exactly `size` lanes (VkPipelineShaderStageRequiredSubgroupSizeCreateInfo):
    // subgroupSizeControl, the compute stage allowed, and the size inside the device's range (vulkan-backend.md 3.6)
    bool canRequireSubgroupSize(u32 size) const {
        return subgroupSizeControl && (requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT) &&
               minSubgroupSize <= size && size <= maxSubgroupSize;
    }
    // How a compute pipeline gets a subgroup of exactly `size` lanes on this device: asked for (Required), or the device's own
    // subgroup size is that and the pipeline asks for nothing (Default: MoltenVK has the subgroup size control feature and
    // lists no stage that may require a size, but its subgroup is 32 on every Apple GPU), or not at all (Unavailable: the
    // pipeline is refused, the kernel has a second variant, vulkan-backend.md 3.6)
    enum class SubgroupAccess : u8 { Required, Default, Unavailable };
    SubgroupAccess subgroupAccess(u32 size) const {
        if (canRequireSubgroupSize(size)) return SubgroupAccess::Required;
        if (subgroupSize == size && minSubgroupSize <= size && size <= maxSubgroupSize) return SubgroupAccess::Default;
        return SubgroupAccess::Unavailable;
    }

    std::vector<std::string> extensions;  // the device's, for the report
    std::vector<std::string> layers;  // the instance's, for the report
};

class Context {
public:
    // Builds the instance, the surface, the device and its queue; empty `error` on success. The function table is filled
    // up to the device level.
    bool create(const ContextOptions& options, std::string& error);
    void destroy();

    FunctionTable functions;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    u32 queueFamily = 0;
    VkPhysicalDeviceMemoryProperties memory{};
    VkPhysicalDeviceLimits limits{};
    DeviceReport report;

    // The validation layer's messages so far (errors and warnings): the spike's pass criterion is zero
    u32 validationErrors = 0, validationWarnings = 0;

    // The memory type of `typeBits` that has `required` properties, or -1
    i32 memoryType(u32 typeBits, VkMemoryPropertyFlags required) const;

    bool formatUsable(VkFormat format, VkFormatFeatureFlags features) const;

private:
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
};

}  // namespace Host::Render::Vulkan
