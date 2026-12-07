// The persisted pipeline cache (PipelineCache.h).
#include "Render/Vulkan/Pipeline/PipelineCache.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace Host::Render::Vulkan {

namespace {

constexpr u32 kMagic = 0x43505A44u;  // "DZPC" in a little-endian file
constexpr u32 kVersion = 1;

struct FileHeader {
    u32 magic = kMagic;
    u32 version = kVersion;
    u64 blobSize = 0;
    u64 blobHash = 0;
};

// FNV-1a over the blob: a check against a truncated or damaged file, not a signature
u64 hashOf(const u8* data, size_t size) {
    u64 hash = 1469598103934665603ull;
    for (size_t i = 0; i < size; i++) {
        hash ^= data[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

}  // namespace

bool PipelineCache::create(Context& context, const std::filesystem::path& file) {
    context_ = &context;
    status_ = PipelineCacheStatus();
    status_.file = file;
    std::vector<u8> blob;
    if (!file.empty()) {
        if (FILE* in = std::fopen(file.string().c_str(), "rb")) {
            FileHeader header;
            if (std::fread(&header, sizeof header, 1, in) != 1 || header.magic != kMagic ||
                header.version != kVersion) {
                status_.rejected = "not a pipeline cache file of this version";
            } else if (header.blobSize == 0 || header.blobSize > (512ull << 20)) {
                status_.rejected = "implausible size";
            } else {
                blob.resize(size_t(header.blobSize));
                if (std::fread(blob.data(), 1, blob.size(), in) != blob.size()) {
                    status_.rejected = "truncated";
                    blob.clear();
                } else if (hashOf(blob.data(), blob.size()) != header.blobHash) {
                    status_.rejected = "hash differs";
                    blob.clear();
                }
            }
            std::fclose(in);
        }
    }
    if (!blob.empty()) {
        // The driver's own header: vendor, device and the cache UUID must be this device's
        VkPipelineCacheHeaderVersionOne driver{};
        if (blob.size() < sizeof driver) {
            status_.rejected = "shorter than a pipeline cache header";
            blob.clear();
        } else {
            std::memcpy(&driver, blob.data(), sizeof driver);
            if (driver.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE ||
                driver.vendorID != context.report.vendorId || driver.deviceID != context.report.deviceId ||
                std::memcmp(driver.pipelineCacheUUID, context.report.pipelineCacheUuid, VK_UUID_SIZE) != 0) {
                status_.rejected = "device differs (another GPU or driver)";
                blob.clear();
            }
        }
    }
    VkPipelineCacheCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = blob.size();
    info.pInitialData = blob.empty() ? nullptr : blob.data();
    if (context.functions.vkCreatePipelineCache(context.device, &info, nullptr, &cache_) != VK_SUCCESS) {
        // A driver that refuses data it just matched by UUID: start empty
        info.initialDataSize = 0;
        info.pInitialData = nullptr;
        blob.clear();
        status_.rejected = "the driver refused the data";
        if (context.functions.vkCreatePipelineCache(context.device, &info, nullptr, &cache_) != VK_SUCCESS)
            return false;
    }
    status_.loaded = !blob.empty();
    status_.loadedBytes = blob.size();
    return true;
}

void PipelineCache::destroy() {
    if (context_ && cache_) context_->functions.vkDestroyPipelineCache(context_->device, cache_, nullptr);
    cache_ = VK_NULL_HANDLE;
    context_ = nullptr;
}

u64 PipelineCache::dataSize() const {
    size_t size = 0;
    if (context_ && cache_) context_->functions.vkGetPipelineCacheData(context_->device, cache_, &size, nullptr);
    return size;
}

bool PipelineCache::save() {
    if (!context_ || !cache_ || status_.file.empty()) return false;
    size_t size = 0;
    if (context_->functions.vkGetPipelineCacheData(context_->device, cache_, &size, nullptr) != VK_SUCCESS || size == 0)
        return false;
    std::vector<u8> blob(size);
    if (context_->functions.vkGetPipelineCacheData(context_->device, cache_, &size, blob.data()) != VK_SUCCESS)
        return false;
    blob.resize(size);
    std::error_code ignored;
    std::filesystem::create_directories(status_.file.parent_path(), ignored);
    std::filesystem::path temporary = status_.file;
    temporary += ".tmp";
    FILE* out = std::fopen(temporary.string().c_str(), "wb");
    if (!out) return false;
    FileHeader header;
    header.blobSize = blob.size();
    header.blobHash = hashOf(blob.data(), blob.size());
    const bool written = std::fwrite(&header, sizeof header, 1, out) == 1 &&
                         std::fwrite(blob.data(), 1, blob.size(), out) == blob.size();
    const bool closed = std::fclose(out) == 0;
    if (!written || !closed) {
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    std::filesystem::rename(temporary, status_.file, ignored);  // replaces the old one whole
    if (ignored) {
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    status_.savedBytes = blob.size();
    return true;
}

}  // namespace Host::Render::Vulkan
