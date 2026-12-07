#pragma once

#include <filesystem>

#include "Render/Vulkan/Frame/Uploader.h"
#include "Tools/VulkanSpike/FullScreenPass.h"
#include "Tools/VulkanSpike/Report.h"

// The spike's checks of the backend's pieces, one function each; each reports its results as lines (Report.h). The first
// needs no device. docs/after-finishing/vulkan-backend.md, section 5.
namespace Host::Render::Vulkan::Spike {

// The barrier inference (Sync/StateTracker.h) on cases whose barriers are known by hand, with no device: the barriers the
// tracker queues are read, not recorded.
void checkStateTracker(Report& report);

// VMA (Memory/Allocator.h): `count` small resources are made and freed; they must share a few device memory blocks, far
// under the device's allocation limit, and the statistics must return to zero.
void checkAllocator(Report& report, Context& context, Allocator& allocator, u32 count);

// The constant ring, the staging buffer (Memory/ConstantRing.h, StagingBuffer.h): alignment, padding to the declared range,
// a full ring, a reset.
void checkRings(Report& report, Context& context, Allocator& allocator);

// The frames in flight (Frame/Frames.h): three of them, in turn, each waiting for its own last use.
void checkFrames(Report& report, Services& services);

// The uploader (Frame/Uploader.h) and the tracker's buffer barriers on the GPU: an upload that fits the frame's staging
// buffer and one that does not (the one-off buffer), both read back.
void checkUploads(Report& report, Services& services, Uploader& uploader);

// Every `.spv` under `root` loaded through the ShaderLibrary (finished, reflected, a single-stage layout each), and what
// the build's finishing step recorded across them.
void checkShaderLibrary(Report& report, Services& services);

// A compute pipeline for every compute entry, cs_cull_lights with the subgroup size 32 the build recorded for it, and the
// dispatch of that one on a depth picture with known tile masks.
void checkComputePipelines(Report& report, Services& services, Uploader& uploader);

// The persisted pipeline cache (Pipeline/PipelineCache.h): saved after the run's pipelines, read back into a second cache.
void checkPipelineCache(Report& report, Services& services, const std::filesystem::path& file);

// What the reflection of an entry says (the spike prints a few)
void printReflection(Report& report, const ShaderEntry& entry);

}  // namespace Host::Render::Vulkan::Spike
