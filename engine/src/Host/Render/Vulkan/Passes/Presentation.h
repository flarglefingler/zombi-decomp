#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Render/Vulkan/FunctionTable.h"

namespace Host::Render::Vulkan {

void registerPresenter();

// What a headset's runtime asks of the instance and the device; before the device is made (ContextOptions)
struct DeviceRequest {
    std::vector<std::string> instanceExtensions, deviceExtensions;
    std::function<VkPhysicalDevice(VkInstance)> physicalDevice;
};
void requestDevice(DeviceRequest request);

}  // namespace Host::Render::Vulkan
