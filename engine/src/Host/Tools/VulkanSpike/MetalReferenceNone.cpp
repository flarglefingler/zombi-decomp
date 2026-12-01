// MetalReference where there is no Metal: no reference (MetalReference.h).
#include "Tools/VulkanSpike/MetalReference.h"

namespace Host::Render::Vulkan::Spike {

bool renderMetalReference(const ReferencePass&, std::vector<u8>&, std::string& error) {
    error = "Metal exists on Apple systems only";
    return false;
}

}  // namespace Host::Render::Vulkan::Spike
