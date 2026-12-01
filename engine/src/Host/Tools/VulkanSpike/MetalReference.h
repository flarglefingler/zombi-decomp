#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Gear/Types.h"

// MetalReference: the spike's reference for a pass, the same full-screen pass drawn through Metal with the game's own
// .metallib libraries (the ones the shipped renderer loads), so a Vulkan result can be measured against the Metal one
// pixel by pixel (vulkan-backend.md 6). It binds a pass as Renderer::Impl does: the constant buffer as bytes at
// buffer(register), the texture at texture(0), the sampler baked in the library, one triangle into a BGRA8 target.
// Apple only (Tools/VulkanSpike/MetalReference.mm).

namespace Host::Render::Vulkan::Spike {

struct ReferencePass {
    std::filesystem::path vertexLibrary;  // .../shaders/core/utils.metallib
    std::string vertexFunction;
    std::filesystem::path fragmentLibrary;
    std::string fragmentFunction;
    u32 sourceWidth = 0, sourceHeight = 0;
    const u8* sourceRgba = nullptr;  // RGBA8 unorm
    i32 uniformSlot = -1;  // buffer(N) of the constant buffer; -1 none
    const void* uniforms = nullptr;
    u32 uniformBytes = 0;
    u32 targetWidth = 0, targetHeight = 0;

    // A pass that fetches its target (the shaft composite: Metal's framebuffer fetch): the target is RGBA16Float and starts as
    // these bytes, loaded not cleared; the texture's sampler is a bilinear clamp one bound at sampler(0)
    bool fetchesTarget = false;
    const void* targetInitial = nullptr;
};

// Draws the pass into a BGRA8 target (RGBA16Float for a fetching pass) and reads it back as it is; false with `error` set when Metal cannot (or off Apple)
bool renderMetalReference(const ReferencePass& pass, std::vector<u8>& pixels, std::string& error);

}  // namespace Host::Render::Vulkan::Spike
