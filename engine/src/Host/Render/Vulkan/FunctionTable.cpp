// The loading of Vulkan's function table (FunctionTable.h).
#include "Render/Vulkan/FunctionTable.h"

namespace Host::Render::Vulkan {

bool FunctionTable::loadGlobal(PFN_vkGetInstanceProcAddr getInstanceProcAddr) {
    vkGetInstanceProcAddr = getInstanceProcAddr;
    if (!vkGetInstanceProcAddr) return false;
    bool all = true;
#define ZD_VK_LOAD_GLOBAL(name)                                                                                        \
    vk##name = reinterpret_cast<PFN_vk##name>(vkGetInstanceProcAddr(VK_NULL_HANDLE, "vk" #name));                      \
    all = all && vk##name != nullptr;
    ZD_VK_GLOBAL_FUNCTIONS(ZD_VK_LOAD_GLOBAL)
#undef ZD_VK_LOAD_GLOBAL
    return all;
}

bool FunctionTable::loadInstance(VkInstance instance, bool debugUtils) {
    bool all = true;
#define ZD_VK_LOAD_INSTANCE(name)                                                                                      \
    vk##name = reinterpret_cast<PFN_vk##name>(vkGetInstanceProcAddr(instance, "vk" #name));                            \
    all = all && vk##name != nullptr;
    ZD_VK_INSTANCE_FUNCTIONS(ZD_VK_LOAD_INSTANCE)
#undef ZD_VK_LOAD_INSTANCE
#define ZD_VK_LOAD_SURFACE(name) vk##name = reinterpret_cast<PFN_vk##name>(vkGetInstanceProcAddr(instance, "vk" #name));
    ZD_VK_SURFACE_FUNCTIONS(ZD_VK_LOAD_SURFACE)
#undef ZD_VK_LOAD_SURFACE
    if (debugUtils) {
        vkCreateDebugUtilsMessengerEXT = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        vkDestroyDebugUtilsMessengerEXT = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
    }
    return all;
}

bool FunctionTable::loadDevice(bool extensions, VkDevice device, const char** missing) {
    *missing = nullptr;
#define ZD_VK_LOAD_DEVICE(name)                                                                                        \
    vk##name = reinterpret_cast<PFN_vk##name>(vkGetDeviceProcAddr(device, "vk" #name));                                \
    if (!vk##name && !*missing) *missing = "vk" #name;
    ZD_VK_DEVICE_FUNCTIONS(ZD_VK_LOAD_DEVICE)
#undef ZD_VK_LOAD_DEVICE
#define ZD_VK_LOAD_PROMOTED(name, suffix)                                                                              \
    vk##name =                                                                                                         \
        reinterpret_cast<PFN_vk##name>(vkGetDeviceProcAddr(device, extensions ? "vk" #name #suffix : "vk" #name));     \
    if (!vk##name && !*missing) *missing = extensions ? "vk" #name #suffix : "vk" #name;
    ZD_VK_PROMOTED_FUNCTIONS(ZD_VK_LOAD_PROMOTED)
#undef ZD_VK_LOAD_PROMOTED
#define ZD_VK_LOAD_SWAPCHAIN(name) vk##name = reinterpret_cast<PFN_vk##name>(vkGetDeviceProcAddr(device, "vk" #name));
    ZD_VK_SWAPCHAIN_FUNCTIONS(ZD_VK_LOAD_SWAPCHAIN)
#undef ZD_VK_LOAD_SWAPCHAIN
    return *missing == nullptr;
}

}  // namespace Host::Render::Vulkan
