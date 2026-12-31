// The Vulkan instance, device and queue (Context.h).
#include "Render/Vulkan/Context.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Host::Render::Vulkan {

namespace {

VKAPI_ATTR VkBool32 VKAPI_CALL onDebugMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                              VkDebugUtilsMessageTypeFlagsEXT,
                                              const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    Context& context = *static_cast<Context*>(user);
    const char* kind = "info";
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        context.validationErrors++;
        kind = "ERROR";
    } else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        context.validationWarnings++;
        kind = "warning";
    } else {
        return VK_FALSE;  // the layer's own chatter
    }
    std::fprintf(stderr, "vulkan validation %s: %s\n", kind, data->pMessage);
    return VK_FALSE;
}

// VK_KHR_portability_subset: in the headers' beta section, so spelled out
constexpr const char* kPortabilitySubset = "VK_KHR_portability_subset";

bool hasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(),
                       [&](const VkExtensionProperties& e) { return !std::strcmp(e.extensionName, name); });
}

// `name` in `enabled`, once, when the driver has it
void enableExtension(std::vector<const char*>& enabled, const std::vector<VkExtensionProperties>& available,
                     const std::string& name) {
    if (std::any_of(enabled.begin(), enabled.end(), [&](const char* other) { return name == other; })) return;
    if (hasExtension(available, name.c_str()))
        enabled.push_back(name.c_str());
    else
        std::fprintf(stderr, "vulkan: no extension %s\n", name.c_str());
}

}  // namespace

i32 Context::memoryType(u32 typeBits, VkMemoryPropertyFlags required) const {
    for (u32 i = 0; i < memory.memoryTypeCount; i++) {
        if ((typeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & required) == required) return i32(i);
    }
    return -1;
}

bool Context::formatUsable(VkFormat format, VkFormatFeatureFlags features) const {
    VkFormatProperties properties{};
    functions.vkGetPhysicalDeviceFormatProperties(physicalDevice, format, &properties);
    return (properties.optimalTilingFeatures & features) == features;
}

bool Context::create(const ContextOptions& options, std::string& error) {
    if (!functions.loadGlobal(options.getInstanceProcAddr)) {
        error = "the Vulkan loader does not give the global functions";
        return false;
    }
    u32 version = VK_API_VERSION_1_0;
    functions.vkEnumerateInstanceVersion(&version);
    report.instanceVersion = version;
    if (version < VK_API_VERSION_1_2) {
        error = "Vulkan 1.2 or newer is required from the loader";
        return false;
    }

    u32 count = 0;
    functions.vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> instanceExtensions(count);
    functions.vkEnumerateInstanceExtensionProperties(nullptr, &count, instanceExtensions.data());
    functions.vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    functions.vkEnumerateInstanceLayerProperties(&count, layers.data());
    for (const VkLayerProperties& layer : layers) report.layers.push_back(layer.layerName);

    std::vector<const char*> enabledExtensions;
    for (const std::string& name : options.instanceExtensions)
        enableExtension(enabledExtensions, instanceExtensions, name);
    VkInstanceCreateFlags instanceFlags = 0;
    // A layered driver (MoltenVK, KosmicKrisp) is a "portability" device: the loader hides it unless asked
    if (hasExtension(instanceExtensions, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        enabledExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        instanceFlags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    bool debugUtils = false;
    std::vector<const char*> enabledLayers;
    if (options.validation) {
        const bool layerThere = std::any_of(layers.begin(), layers.end(), [](const VkLayerProperties& layer) {
            return !std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation");
        });
        if (layerThere && hasExtension(instanceExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
            enabledLayers.push_back("VK_LAYER_KHRONOS_validation");
            enabledExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            debugUtils = true;
        } else {
            std::fprintf(stderr, "vulkan: the validation layer was asked for and is not installed\n");
        }
    }

    VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    application.pApplicationName = options.applicationName.c_str();
    application.pEngineName = "ZOMBI";
    application.apiVersion = std::min(version, VK_API_VERSION_1_3);
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.flags = instanceFlags;
    instanceInfo.pApplicationInfo = &application;
    instanceInfo.enabledExtensionCount = u32(enabledExtensions.size());
    instanceInfo.ppEnabledExtensionNames = enabledExtensions.data();
    instanceInfo.enabledLayerCount = u32(enabledLayers.size());
    instanceInfo.ppEnabledLayerNames = enabledLayers.data();
    if (VkResult result = functions.vkCreateInstance(&instanceInfo, nullptr, &instance); result != VK_SUCCESS) {
        error = "vkCreateInstance failed (" + std::to_string(int(result)) + ")";
        if (result == VK_ERROR_LAYER_NOT_PRESENT)
            error +=
                ": the validation layer is listed and did not load (a Homebrew install needs DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib)";
        return false;
    }
    if (!functions.loadInstance(instance, debugUtils)) {
        error = "the instance functions are missing";
        return false;
    }
    if (debugUtils && functions.vkCreateDebugUtilsMessengerEXT) {
        VkDebugUtilsMessengerCreateInfoEXT messengerInfo{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        messengerInfo.messageSeverity =
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messengerInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                    VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        messengerInfo.pfnUserCallback = onDebugMessage;
        messengerInfo.pUserData = this;
        functions.vkCreateDebugUtilsMessengerEXT(instance, &messengerInfo, nullptr, &messenger_);
    }
    if (options.createSurface) {
        surface = options.createSurface(instance);
        if (surface == VK_NULL_HANDLE) {
            error = "the window's Vulkan surface could not be made";
            return false;
        }
    }

    // These four extensions supply the 1.3 commands used by the renderer.
    constexpr const char* promoted[] = {
        VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME,
        VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME, VK_EXT_EXTENDED_DYNAMIC_STATE_2_EXTENSION_NAME};
    bool extensions = false;
    std::string reason = "requires Vulkan 1.2 or newer";
    functions.vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    functions.vkEnumeratePhysicalDevices(instance, &count, devices.data());
    if (devices.empty()) {
        error = "no Vulkan device (is a driver installed? MoltenVK, KosmicKrisp or a GPU vendor's)";
        return false;
    }
    const VkPhysicalDevice preferred = options.preferredDevice ? options.preferredDevice(instance) : VK_NULL_HANDLE;
    int bestScore = -1;
    for (VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        functions.vkGetPhysicalDeviceProperties2(candidate, &properties);
        const u32 api = std::min(application.apiVersion, properties.properties.apiVersion);
        if (api < VK_API_VERSION_1_2) continue;
        const bool legacy = api < VK_API_VERSION_1_3;
        functions.vkEnumerateDeviceExtensionProperties(candidate, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> available(count);
        functions.vkEnumerateDeviceExtensionProperties(candidate, nullptr, &count, available.data());
        std::string missing;
        if ((surface || options.presentation) && !hasExtension(available, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
            missing += " VK_KHR_swapchain";
        if (legacy)
            for (auto name : promoted)
                if (!hasExtension(available, name)) missing += std::string(" ") + name;
        if (!missing.empty()) {
            reason = std::string(properties.properties.deviceName) + " lacks" + missing;
            continue;
        }
        VkPhysicalDeviceExtendedDynamicState2FeaturesEXT state2{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT};
        VkPhysicalDeviceExtendedDynamicStateFeaturesEXT state{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, &state2};
        VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES,
                                                      legacy ? &state : nullptr};
        VkPhysicalDeviceDynamicRenderingFeatures rendering{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES,
                                                           &sync};
        VkPhysicalDeviceFeatures2 supported{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &rendering};
        functions.vkGetPhysicalDeviceFeatures2(candidate, &supported);
        if (!rendering.dynamicRendering || !sync.synchronization2 ||
            (legacy && (!state.extendedDynamicState || !state2.extendedDynamicState2))) {
            reason = "requires dynamic rendering, synchronization2 and extended dynamic state 1 and 2";
            continue;
        }
        reason = "requires a graphics, compute and presenting queue";
        functions.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        functions.vkGetPhysicalDeviceQueueFamilyProperties(candidate, &count, families.data());
        int family = -1;
        for (u32 i = 0; i < families.size(); i++) {
            const VkQueueFlags need = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((families[i].queueFlags & need) != need) continue;
            VkBool32 present = VK_TRUE;
            if (surface) functions.vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &present);
            if (present) {
                family = int(i);
                break;
            }
        }
        if (family < 0) continue;
        const bool discrete = properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        const int score = candidate == preferred ? 3 : discrete ? 2 : 1;
        if (score > bestScore) {
            bestScore = score;
            extensions = legacy;
            report.negotiatedVersion = legacy ? VK_API_VERSION_1_2 : VK_API_VERSION_1_3;
            physicalDevice = candidate;
            queueFamily = u32(family);
        }
    }
    if (physicalDevice == VK_NULL_HANDLE) {
        error = "no compatible Vulkan device: " + reason;
        return false;
    }

    functions.vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> deviceExtensions(count);
    functions.vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, deviceExtensions.data());
    for (const VkExtensionProperties& extension : deviceExtensions)
        report.extensions.push_back(extension.extensionName);

    // What the device says
    VkPhysicalDeviceVulkan11Properties properties11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceVulkan12Properties properties12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties properties13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
    properties11.pNext = &properties12;
    if (!extensions) properties12.pNext = &properties13;
    VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    properties.pNext = &properties11;
    functions.vkGetPhysicalDeviceProperties2(physicalDevice, &properties);
    limits = properties.properties.limits;
    functions.vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
    report.name = properties.properties.deviceName;
    report.driverName = properties12.driverName;
    report.driverInfo = properties12.driverInfo;
    report.driverId = properties12.driverID;
    report.vendorId = properties.properties.vendorID;
    report.apiVersion = properties.properties.apiVersion;
    report.type = properties.properties.deviceType;
    report.subgroupSize = properties11.subgroupSize;
    report.minSubgroupSize = extensions ? report.subgroupSize : properties13.minSubgroupSize;
    report.maxSubgroupSize = extensions ? report.subgroupSize : properties13.maxSubgroupSize;
    report.requiredSubgroupSizeStages = properties13.requiredSubgroupSizeStages;
    report.deviceId = properties.properties.deviceID;
    report.driverVersion = properties.properties.driverVersion;
    std::memcpy(report.pipelineCacheUuid, properties.properties.pipelineCacheUUID, VK_UUID_SIZE);
    report.maxSamplers = limits.maxPerStageDescriptorSamplers;
    report.maxBoundDescriptorSets = limits.maxBoundDescriptorSets;
    report.maxMemoryAllocationCount = limits.maxMemoryAllocationCount;
    report.portabilitySubset = hasExtension(deviceExtensions, kPortabilitySubset);

    VkPhysicalDeviceDynamicRenderingLocalReadFeatures localRead{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES};
    VkPhysicalDeviceVulkan11Features features11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features features13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    features11.pNext = &features12;
    if (!extensions) features12.pNext = &features13;
    features13.pNext = &localRead;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    features.pNext = &features11;
    functions.vkGetPhysicalDeviceFeatures2(physicalDevice, &features);
    report.dynamicRendering = extensions || features13.dynamicRendering;
    report.synchronization2 = extensions || features13.synchronization2;
    report.subgroupSizeControl = features13.subgroupSizeControl;
    report.computeFullSubgroups = features13.computeFullSubgroups;
    report.timelineSemaphore = features12.timelineSemaphore;
    report.shaderFloat16 = features12.shaderFloat16;
    report.dynamicRenderingLocalRead =
        localRead.dynamicRenderingLocalRead &&
        (report.apiVersion >= VK_API_VERSION_1_4 ||
         hasExtension(deviceExtensions, VK_KHR_DYNAMIC_RENDERING_LOCAL_READ_EXTENSION_NAME));
    report.textureCompressionBC = features.features.textureCompressionBC;
    report.samplerAnisotropy = features.features.samplerAnisotropy;
    if (!report.dynamicRendering || !report.synchronization2) {
        error = "the device lacks dynamic rendering or synchronization2 (Vulkan 1.3 features)";
        return false;
    }

    // The device: only what the report says is there, switched on
    VkPhysicalDeviceVulkan13Features enable13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    enable13.dynamicRendering = VK_TRUE;
    enable13.synchronization2 = VK_TRUE;
    enable13.subgroupSizeControl = features13.subgroupSizeControl;
    enable13.computeFullSubgroups = features13.computeFullSubgroups;
    VkPhysicalDeviceDynamicRenderingLocalReadFeatures enableLocalRead{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES};
    enableLocalRead.dynamicRenderingLocalRead = report.dynamicRenderingLocalRead;
    if (report.dynamicRenderingLocalRead) enable13.pNext = &enableLocalRead;
    // shaderFloat16 is optional: the one entry that needs it (PS_ComputeZoomBlur, the HALF library) has a 32-bit variant
    // for a device without it (vulkan-backend.md 3.6, item 4)
    VkPhysicalDeviceVulkan12Features enable12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    enable12.shaderFloat16 = features12.shaderFloat16;
    VkPhysicalDeviceExtendedDynamicState2FeaturesEXT state2{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT, nullptr, VK_TRUE};
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT state{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT, &state2, VK_TRUE};
    VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, &state,
                                                  VK_TRUE};
    VkPhysicalDeviceDynamicRenderingFeatures rendering{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES,
                                                       &sync, VK_TRUE};
    if (extensions)
        enable12.pNext = &rendering;
    else
        enable12.pNext = &enable13;
    VkPhysicalDeviceFeatures2 enable{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    enable.pNext = &enable12;
    enable.features.samplerAnisotropy = features.features.samplerAnisotropy;
    enable.features.textureCompressionBC = features.features.textureCompressionBC;
    enable.features.independentBlend = features.features.independentBlend;
    enable.features.depthClamp = features.features.depthClamp;
    enable.features.fragmentStoresAndAtomics = features.features.fragmentStoresAndAtomics;
    enable.features.shaderSampledImageArrayDynamicIndexing = features.features.shaderSampledImageArrayDynamicIndexing;
    enable.features.shaderStorageImageWriteWithoutFormat = features.features.shaderStorageImageWriteWithoutFormat;
    enable.features.fillModeNonSolid = features.features.fillModeNonSolid;
    enable12.samplerMirrorClampToEdge = features12.samplerMirrorClampToEdge;

    std::vector<const char*> enabledDeviceExtensions;
    if (extensions)
        for (auto name : promoted) enabledDeviceExtensions.push_back(name);
    if (surface || options.presentation)
        enabledDeviceExtensions.push_back(
            VK_KHR_SWAPCHAIN_EXTENSION_NAME);  // a run without a window has no surface extension
    if (report.portabilitySubset) enabledDeviceExtensions.push_back(kPortabilitySubset);
    report.memoryBudget = hasExtension(deviceExtensions, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (report.memoryBudget) enabledDeviceExtensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (report.dynamicRenderingLocalRead && report.apiVersion < VK_API_VERSION_1_4)
        enabledDeviceExtensions.push_back(VK_KHR_DYNAMIC_RENDERING_LOCAL_READ_EXTENSION_NAME);
    for (const std::string& name : options.deviceExtensions)
        enableExtension(enabledDeviceExtensions, deviceExtensions, name);

    const f32 priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = queueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;
    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.pNext = &enable;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = u32(enabledDeviceExtensions.size());
    deviceInfo.ppEnabledExtensionNames = enabledDeviceExtensions.data();
    if (VkResult result = functions.vkCreateDevice(physicalDevice, &deviceInfo, nullptr, &device);
        result != VK_SUCCESS) {
        error = "vkCreateDevice failed (" + std::to_string(int(result)) + ")";
        return false;
    }
    const char* missing = nullptr;
    if (!functions.loadDevice(extensions, device, &missing)) {
        error = std::string("the device function ") + missing + " is missing";
        return false;
    }
    functions.vkGetDeviceQueue(device, queueFamily, 0, &queue);

    report.depthStencil32 = formatUsable(VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
    report.depthStencil24 = formatUsable(VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT);
    return true;
}

void Context::destroy() {
    if (device) {
        functions.vkDeviceWaitIdle(device);
        functions.vkDestroyDevice(device, nullptr);
        device = VK_NULL_HANDLE;
    }
    if (surface) {
        functions.vkDestroySurfaceKHR(instance, surface, nullptr);
        surface = VK_NULL_HANDLE;
    }
    if (messenger_ && functions.vkDestroyDebugUtilsMessengerEXT)
        functions.vkDestroyDebugUtilsMessengerEXT(instance, messenger_, nullptr);
    messenger_ = VK_NULL_HANDLE;
    if (instance) {
        functions.vkDestroyInstance(instance, nullptr);
        instance = VK_NULL_HANDLE;
    }
}

}  // namespace Host::Render::Vulkan
