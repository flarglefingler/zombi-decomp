#pragma once

#include <filesystem>
#include <string>

#include "Render/Vulkan/Context.h"

// PipelineCache: the driver's pipeline cache, kept between runs in the game's config folder, so the second start of the
// game does not compile the 58 `makePipeline` calls (and the blend, decal and mask variants that multiply them) again.
//
// The file is the driver's blob (vkGetPipelineCacheData) in a small wrapper: a magic and version, the blob's size and a hash
// of it. What is read back is checked before the driver sees it, because a corrupt cache can crash a driver: the wrapper's
// hash and size must agree, and the blob's own header (vendor, device and the pipeline cache UUID of
// VkPipelineCacheHeaderVersionOne) must be the device's, which also makes a cache from another GPU or another driver version
// a miss and not an error. A file that fails any check is dropped (and said so in status().rejected) and the run starts
// with an empty cache. The file is written to a temporary name and renamed over the old one, so a run that is killed
// leaves the old cache whole. vulkan-backend.md 7, step V4a.

namespace Host::Render::Vulkan {

struct PipelineCacheStatus {
    std::filesystem::path file;
    bool loaded = false;  // the file existed and the driver was given its blob
    u64 loadedBytes = 0;  // the blob's size
    std::string rejected;  // why a file that existed was not used ("", or "device differs", "hash differs", ...)
    u64 savedBytes = 0;  // the blob's size at the last save
};

class PipelineCache {
public:
    // `file` empty: a cache that lives for the run only. The folder of `file` is made when the cache is saved.
    bool create(Context& context, const std::filesystem::path& file);
    void destroy();  // does not save: the owner decides when (at exit, and after a level's pipelines)

    // Writes the cache's data to the file; false when there is no file, nothing in the cache, or the write failed
    bool save();

    VkPipelineCache handle() const { return cache_; }
    const PipelineCacheStatus& status() const { return status_; }
    u64 dataSize() const;  // what the driver holds now

private:
    Context* context_ = nullptr;
    VkPipelineCache cache_ = VK_NULL_HANDLE;
    PipelineCacheStatus status_;
};

}  // namespace Host::Render::Vulkan
