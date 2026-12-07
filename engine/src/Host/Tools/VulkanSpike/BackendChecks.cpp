// The spike's checks of the backend's pieces (BackendChecks.h).
#include "Tools/VulkanSpike/BackendChecks.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "Render/Vulkan/Descriptor/DescriptorAllocator.h"
#include "Render/Vulkan/Pipeline/PipelineBuilder.h"
#include "Render/Vulkan/Pipeline/PipelineCache.h"
#include "Tools/VulkanSpike/SpikeHelpers.h"

namespace fs = std::filesystem;

namespace Host::Render::Vulkan::Spike {

namespace {

// A list of what a check found wrong, one line at the end
struct Findings {
    std::string wrong;
    u32 cases = 0;

    void expect(bool ok, const std::string& what) {
        cases++;
        if (ok) return;
        if (!wrong.empty()) wrong += "; ";
        wrong += what;
    }
};

VkImage fakeImage(u64 number) { return reinterpret_cast<VkImage>(uintptr_t(number)); }

VkBuffer fakeBuffer(u64 number) { return reinterpret_cast<VkBuffer>(uintptr_t(number)); }

int barrierCalls = 0;
void VKAPI_CALL countBarrier(VkCommandBuffer, const VkDependencyInfo*) { barrierCalls++; }

std::string kb(u64 bytes) {
    return bytes >= (1u << 20) ? std::to_string(bytes >> 20) + " MiB" : std::to_string(bytes >> 10) + " KiB";
}

}  // namespace

void checkStateTracker(Report& report) {
    Findings found;
    FunctionTable calls;
    calls.vkCmdPipelineBarrier2 = countBarrier;
    StateTracker tracker;
    // The barriers a use queued, taken (and flushed: the tracker's count of emitted ones follows)
    auto take = [&]() {
        std::vector<VkImageMemoryBarrier2> barriers = tracker.pendingImageBarriers();
        tracker.flush(calls, VK_NULL_HANDLE);
        return barriers;
    };
    const VkImageAspectFlags colour = VK_IMAGE_ASPECT_COLOR_BIT;

    // One texture: uploaded, sampled, sampled in another stage, then drawn into
    const VkImage image = fakeImage(1);
    tracker.addImage(image, colour, 1, 1);
    tracker.use(image, ImageUse::TransferDestination);
    auto b = take();
    found.expect(b.size() == 1 && b[0].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
                     b[0].newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
                     b[0].srcStageMask == VK_PIPELINE_STAGE_2_NONE,
                 "a new image's first use is one layout change from nothing");
    tracker.use(image, ImageUse::TransferDestination);
    b = take();
    found.expect(b.size() == 1 && b[0].oldLayout == b[0].newLayout &&
                     b[0].srcAccessMask == VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 "a second write waits for the first (same layout, a write-after-write barrier)");
    tracker.use(image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    b = take();
    found.expect(b.size() == 1 && b[0].oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
                     b[0].newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL &&
                     b[0].srcStageMask == VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT &&
                     b[0].dstStageMask == VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 "sampling after the upload: transfer write to fragment shader read, with the layout change");
    tracker.use(image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    found.expect(take().empty(), "sampling again in the same stage needs nothing");
    tracker.use(image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    b = take();
    found.expect(
        b.size() == 1 && b[0].oldLayout == b[0].newLayout &&
            b[0].dstStageMask == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
        "the first read in another stage is made visible to it (the upload was only made visible to the fragment stage)");
    tracker.use(image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    found.expect(take().empty(), "and the second read in that stage needs nothing");
    tracker.use(image, ImageUse::ColorAttachment);
    b = take();
    found.expect(b.size() == 1 && b[0].newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
                     (b[0].srcStageMask & VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) &&
                     (b[0].srcStageMask & VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT),
                 "a write after reads waits for every stage that read (write-after-read)");
    found.expect(tracker.layout(image) == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, "the tracker knows the layout");
    tracker.use(image, ImageUse::ColorAttachment);
    b = take();
    found.expect(b.size() == 1 && b[0].oldLayout == b[0].newLayout,
                 "a second pass into the target waits for the first");

    // A texture with three mip levels: the upload is one barrier; the sampling of one level and then of all
    const VkImage mips = fakeImage(2);
    tracker.addImage(mips, colour, 3, 1);
    tracker.use(mips, ImageUse::TransferDestination);
    b = take();
    found.expect(b.size() == 1 && b[0].subresourceRange.levelCount == 3, "three mip levels in one transfer barrier");
    SubresourceRange base;
    base.mipCount = 1;
    tracker.use(mips, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, base);
    b = take();
    found.expect(b.size() == 1 && b[0].subresourceRange.baseMipLevel == 0 && b[0].subresourceRange.levelCount == 1,
                 "sampling the base level moves that level only");
    tracker.use(mips, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT);
    b = take();
    found.expect(b.size() == 1 && b[0].subresourceRange.baseMipLevel == 1 && b[0].subresourceRange.levelCount == 2,
                 "sampling the whole chain moves the two levels left, as one range");

    // A cube map: six layers
    const VkImage cube = fakeImage(3);
    tracker.addImage(cube, colour, 1, 6);
    tracker.use(cube, ImageUse::TransferDestination);
    b = take();
    found.expect(b.size() == 1 && b[0].subresourceRange.layerCount == 6, "six faces in one barrier");
    SubresourceRange face;
    face.baseLayer = 2;
    face.layerCount = 1;
    tracker.use(cube, ImageUse::Sampled, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, face);
    b = take();
    found.expect(b.size() == 1 && b[0].subresourceRange.baseArrayLayer == 2 && b[0].subresourceRange.layerCount == 1,
                 "one face alone");

    // A swapchain image: acquired (contents dropped), drawn, copied from, presented
    const VkImage back = fakeImage(4);
    tracker.addImage(back, colour, 1, 1);
    tracker.use(back, ImageUse::Sampled);  // a stale state to drop
    take();
    tracker.invalidateImage(back, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    tracker.use(back, ImageUse::ColorAttachment);
    b = take();
    found.expect(b.size() == 1 && b[0].oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
                     b[0].srcStageMask == VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 "an acquired image starts from UNDEFINED and waits for the image-available semaphore's stage");
    tracker.use(back, ImageUse::Present);
    b = take();
    found.expect(b.size() == 1 && b[0].newLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR &&
                     b[0].dstStageMask == VK_PIPELINE_STAGE_2_NONE &&
                     b[0].srcStageMask == VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                 "present: the colour write to the presentation layout, nothing after");

    // A target that the pass also reads (dynamic rendering local read)
    const VkImage fetched = fakeImage(5);
    tracker.addImage(fetched, colour, 1, 1);
    tracker.use(fetched, ImageUse::TransferDestination);
    take();
    tracker.use(fetched, ImageUse::ColorAttachmentLocalRead);
    b = take();
    found.expect(b.size() == 1 && b[0].newLayout == VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ &&
                     (b[0].dstAccessMask & VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT),
                 "a target read as an input attachment is in the local-read layout");

    // An image the tracker does not know is left alone; a removed one is forgotten
    tracker.use(fakeImage(99), ImageUse::Sampled);
    found.expect(tracker.pendingBarriers() == 0, "an unknown image queues nothing");
    tracker.removeImage(fetched);
    found.expect(tracker.layout(fetched) == VK_IMAGE_LAYOUT_UNDEFINED, "a removed image is forgotten");

    // Buffers: a first write needs nothing, a read after it a barrier, a second read none, a write after a read one
    const VkBuffer buffer = fakeBuffer(1);
    tracker.addBuffer(buffer);
    tracker.useBuffer(buffer, BufferUse::TransferDestination);
    found.expect(tracker.pendingBarriers() == 0, "the first use of a buffer needs no barrier");
    tracker.useBuffer(buffer, BufferUse::VertexRead);
    found.expect(tracker.pendingBarriers() == 1, "a vertex read after the upload: one buffer barrier");
    take();
    tracker.useBuffer(buffer, BufferUse::VertexRead);
    found.expect(tracker.pendingBarriers() == 0, "a second vertex read needs none");
    tracker.useBuffer(buffer, BufferUse::StorageWrite, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    found.expect(tracker.pendingBarriers() == 1, "a compute write after the reads waits for them");
    take();
    tracker.useBuffer(buffer, BufferUse::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    found.expect(tracker.pendingBarriers() == 1, "a compute read of what the compute wrote");
    take();

    found.expect(barrierCalls > 0 && tracker.totalBarriers() >= u64(barrierCalls),
                 "every flush recorded one vkCmdPipelineBarrier2");
    report.line(found.wrong.empty(), "state tracker (no device)",
                std::to_string(found.cases) + " cases, " + std::to_string(tracker.totalBarriers()) +
                    " barriers emitted" + (found.wrong.empty() ? "" : ": " + found.wrong));
}

void checkAllocator(Report& report, Context& context, Allocator& allocator, u32 count) {
    std::vector<Buffer> buffers;
    std::vector<Image> images;
    const u32 bufferCount = count - count / 8;
    const u32 imageCount = count / 8;
    bool made = true;
    for (u32 i = 0; i < bufferCount && made; i++) {
        BufferDescription description;
        description.size = 256 + (i % 7) * 64;
        description.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        description.use = (i % 3 == 0) ? MemoryUse::GpuOnly : MemoryUse::Upload;
        Buffer buffer;
        made = allocator.createBuffer(description, buffer);
        if (made) buffers.push_back(buffer);
    }
    for (u32 i = 0; i < imageCount && made; i++) {
        ImageDescription description;
        description.width = description.height = 32 + (i % 4) * 16;
        description.mipLevels = 3;
        description.format = VK_FORMAT_R8G8B8A8_UNORM;
        description.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        Image image;
        made = allocator.createImage(description, image);
        if (made) images.push_back(image);
    }
    const AllocatorStatistics during = allocator.statistics();
    for (Buffer& buffer : buffers) allocator.destroyBuffer(buffer);
    for (Image& image : images) allocator.destroyImage(image);
    const AllocatorStatistics after = allocator.statistics();
    const u32 made_ = u32(buffers.size() + images.size());
    // Sub-allocated: the allocations share a few blocks, and stay far from the device's limit of memory allocations
    const bool shared = during.blockCount * 10 <= during.allocationCount &&
                        during.blockCount < context.report.maxMemoryAllocationCount / 8;
    // VMA keeps its allocations: a buffer or image may take a dedicated block when the driver prefers it, so the count is
    // at least what was made, not exactly
    report.line(made && made_ == count && during.allocationCount >= count && shared && after.allocationCount == 0 &&
                    after.blockBytes <= during.blockBytes,
                "allocator (VMA sub-allocation)",
                std::to_string(made_) + " resources in " + std::to_string(during.blockCount) +
                    " device memory blocks (" + kb(during.blockBytes) + "; the device allows " +
                    std::to_string(context.report.maxMemoryAllocationCount) + " allocations), " +
                    std::to_string(after.allocationCount) + " allocations left after freeing them");
    Allocator::HeapBudget budgets[VK_MAX_MEMORY_HEAPS];
    const u32 heaps = allocator.heapBudgets(budgets, VK_MAX_MEMORY_HEAPS);
    std::string text;
    for (u32 i = 0; i < heaps; i++)
        text += (i ? ", " : "") + std::string("heap ") + std::to_string(i) + " " + kb(budgets[i].usage) + " of " +
                kb(budgets[i].budget);
    report.note("memory budgets", text + (context.report.memoryBudget ? " (VK_EXT_memory_budget)" : " (estimated)"));
}

void checkRings(Report& report, Context& context, Allocator& allocator) {
    Findings found;
    ConstantRing ring;
    const VkDeviceSize capacity = 16384;
    if (!ring.create(context, allocator, capacity)) {
        report.line(false, "constant ring", "cannot be made");
        return;
    }
    const u32 limit = u32(context.limits.minUniformBufferOffsetAlignment);
    found.expect(ring.alignment() >= limit && (ring.alignment() & (ring.alignment() - 1)) == 0,
                 "the alignment is the device's (" + std::to_string(limit) + ") or more, a power of two");
    u8 data[100];
    for (u32 i = 0; i < sizeof data; i++) data[i] = u8(i + 1);
    ConstantBlock a, b, c;
    found.expect(ring.write(data, 16, a, 16) && a.dynamicOffset == 0, "the first block at 0");
    found.expect(ring.write(data, 100, b, 160) && b.dynamicOffset % ring.alignment() == 0 && b.dynamicOffset >= 16 &&
                     std::memcmp(b.pointer, data, 100) == 0,
                 "a block at an aligned offset, with its data");
    bool padded = true;
    for (u32 i = 100; i < 160; i++) padded = padded && b.pointer[i] == 0;
    found.expect(padded, "a block declared larger than its data is zero past the data");
    found.expect(ring.write(data, 8, c, 0) && c.dynamicOffset >= b.dynamicOffset + 160,
                 "the next block starts after the whole declared range of the last");
    ConstantBlock refused;
    // (MoltenVK reports maxUniformBufferRange as 4 GiB - 1: no range exceeds it, and the ring's own capacity refuses first)
    if (context.limits.maxUniformBufferRange < 0xFFFFFFF0u)
        found.expect(!ring.write(data, 16, refused, context.limits.maxUniformBufferRange + 4),
                     "a range over maxUniformBufferRange is refused");
    found.expect(!ring.write(data, 16, refused, u32(capacity) + 16), "a range past the ring's end is refused");
    u32 blocks = 0;
    ConstantBlock last;
    while (ring.write(data, 64, last, 64) && blocks < 100000) blocks++;
    found.expect(blocks > 0 && ring.used() <= capacity && last.dynamicOffset + 64 <= capacity,
                 "a full ring refuses a block and never writes past its end");
    const VkDeviceSize peak = ring.peak();
    ring.reset();
    ConstantBlock again;
    found.expect(ring.used() == 0 && ring.write(data, 16, again, 16) && again.dynamicOffset == 0 && ring.peak() == peak,
                 "a reset starts again at 0 and the peak is kept");
    ring.flush();
    ring.destroy();

    StagingBuffer staging;
    if (!staging.create(allocator, 4096)) {
        report.line(false, "staging buffer", "cannot be made");
        return;
    }
    StagingSlice s1, s2, s3;
    found.expect(staging.allocate(100, 64, s1) && staging.allocate(100, 64, s2) && s2.offset == 128 &&
                     s2.offset % 64 == 0 && s1.pointer + 128 == s2.pointer,
                 "staging slices at their alignment");
    found.expect(!staging.allocate(4096, 16, s3), "a slice that does not fit is refused");
    staging.reset();
    found.expect(staging.used() == 0 && staging.allocate(4096, 16, s3) && staging.peak() == 4096,
                 "a reset frees the buffer, a slice may take all of it");
    staging.destroy();
    report.line(found.wrong.empty(), "constant ring, staging buffer",
                std::to_string(found.cases) + " cases, minUniformBufferOffsetAlignment " + std::to_string(limit) +
                    ", maxUniformBufferRange " + std::to_string(context.limits.maxUniformBufferRange) +
                    (found.wrong.empty() ? "" : ": " + found.wrong));
}

void checkFrames(Report& report, Services& services) {
    Findings found;
    const u64 before = services.frames.framesBegun();
    std::vector<u32> order;
    for (u32 i = 0; i < 2 * kFramesInFlight; i++) {
        Frame& frame = services.frames.begin();
        order.push_back(frame.index);
        // Something written to the ring and the staging buffer, as a frame does; the next use of the slot comes after its fence
        ConstantBlock block;
        u8 byte[16] = {1};
        found.expect(frame.constants.write(byte, 16, block, 16), "the frame's ring takes a block");
        found.expect(frame.constants.used() == 16, "and was empty when the frame began");
        found.expect(services.frames.submit(frame), "the frame submits");
    }
    services.frames.waitIdle();
    for (u32 i = 0; i < order.size(); i++)
        found.expect(order[i] == i % kFramesInFlight, "the frames come round in turn");
    found.expect(services.frames.framesBegun() == before + 2 * kFramesInFlight, "the counter follows");
    // A frame that is begun and cancelled comes round again at once, with its fence still signalled
    Frame& cancelled = services.frames.begin();
    const u32 index = cancelled.index;
    services.frames.cancel(cancelled);
    Frame& next = services.frames.begin();
    found.expect(next.index == index, "a cancelled frame's slot is the next frame's");
    services.frames.submit(next);
    services.frames.waitIdle();
    report.line(found.wrong.empty(), "frames in flight (3)",
                std::to_string(order.size()) + " frames in turn " + std::to_string(kFramesInFlight) +
                    " slots, 1 cancelled" + (found.wrong.empty() ? "" : ": " + found.wrong));
}

void checkUploads(Report& report, Services& services, Uploader& uploader) {
    Findings found;
    const VkDeviceSize small = 256 * 1024;  // fits the frame's staging buffer
    const VkDeviceSize large = services.frames.at(0).staging.capacity() + (4u << 20);  // does not
    Buffer destination, readback;
    const VkDeviceSize total = small + large;
    if (!makeBuffer(services, total, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                    MemoryUse::GpuOnly, destination) ||
        !makeBuffer(services, 64 * 1024, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::Readback, readback)) {
        report.line(false, "uploads", "cannot make the buffers");
        return;
    }
    std::vector<u8> bytes(total);
    u32 state = 12345;
    for (u8& byte : bytes) {
        state = state * 1664525u + 1013904223u;
        byte = u8(state >> 24);
    }
    const u32 oneOffBefore = uploader.oneOffUploads();
    bool uploaded = runFrame(services, [&](Frame& frame) {
        return uploader.uploadBuffer(frame, destination, 0, bytes.data(), small) &&
               uploader.uploadBuffer(frame, destination, small, bytes.data() + small, large);
    });
    found.expect(uploaded, "both uploads were recorded");
    found.expect(uploader.oneOffUploads() == oneOffBefore + 1,
                 "the one bigger than the staging buffer went through a one-off buffer");
    // Read two windows back: the start of the first upload and the end of the second (the barrier is the tracker's)
    const VkDeviceSize window = 32 * 1024;
    const VkDeviceSize offsets[2] = {0, total - window};
    for (int i = 0; i < 2; i++) {
        const bool read = runFrame(services, [&](Frame& frame) {
            services.tracker.useBuffer(destination.buffer, BufferUse::TransferSource);
            services.tracker.useBuffer(readback.buffer, BufferUse::TransferDestination);
            services.tracker.flush(services.context.functions, frame.commands);
            const VkBufferCopy region{offsets[i], 0, window};
            services.context.functions.vkCmdCopyBuffer(frame.commands, destination.buffer, readback.buffer, 1, &region);
            return true;
        });
        services.allocator.invalidate(readback);
        found.expect(read && std::memcmp(readback.mapped, bytes.data() + offsets[i], window) == 0,
                     "the bytes read back from the device buffer are the bytes uploaded (window " + std::to_string(i) +
                         ")");
    }
    dropBuffer(services, destination);
    dropBuffer(services, readback);
    report.line(found.wrong.empty(), "uploads (staging, one-off, barriers)",
                kb(small) + " through the frame's staging buffer, " + kb(large) +
                    " through a one-off buffer, read back" + (found.wrong.empty() ? "" : ": " + found.wrong));
}

void printReflection(Report& report, const ShaderEntry& entry) {
    const ShaderReflection& r = entry.reflection;
    std::string text = std::string("model ") + std::to_string(r.executionModel);
    if (r.localSize[0])
        text += ", local " + std::to_string(r.localSize[0]) + "x" + std::to_string(r.localSize[1]) + "x" +
                std::to_string(r.localSize[2]);
    text += ", invariant " + std::to_string(entry.finish.invariantMarked) + ", pow guards " +
            std::to_string(entry.finish.powGuarded);
    if (entry.finish.requiredSubgroupSize) text += ", subgroup " + std::to_string(entry.finish.requiredSubgroupSize);
    for (const BakedSampler& sampler : entry.finish.bakedSamplers) text += ", baked " + sampler.toText();
    report.note((entry.library + "/" + entry.name).c_str(), text);
    for (const ReflectedBinding& binding : r.bindings) {
        std::string line = "set " + std::to_string(binding.set) + " binding " + std::to_string(binding.binding) + " " +
                           describe(binding.kind);
        if (binding.count != 1) line += " x" + std::to_string(binding.count);
        if (binding.blockSize) line += ", " + std::to_string(binding.blockSize) + " bytes";
        if (binding.runtimeArray) line += ", runtime array";
        report.note("", line);
    }
}

void checkShaderLibrary(Report& report, Services& services) {
    const fs::path root = services.shaders.root();
    struct Item {
        std::string library, entry;
    };
    std::vector<Item> items;
    for (const fs::directory_entry& file : fs::recursive_directory_iterator(root)) {
        if (file.path().extension() != ".spv") continue;
        items.push_back({fs::relative(file.path().parent_path(), root).generic_string(), file.path().stem().string()});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) { return a.library + a.entry < b.library + b.entry; });

    u32 loaded = 0, layouts = 0, vertex = 0, invariant = 0, guarded = 0, guards = 0, baked = 0, bakedEntries = 0,
        subgroup = 0, float16 = 0, compute = 0;
    u32 maxBuffers = 0, maxTextures = 0, maxSamplers = 0, maxInputs = 0, maxSet = 0;
    u32 bindingsPerSet[kDescriptorSetCount] = {};
    std::string firstError;
    for (const Item& item : items) {
        std::string error;
        const ShaderEntry* entry = services.shaders.load(item.library, item.entry, error);
        if (!entry) {
            if (firstError.empty()) firstError = item.library + "/" + item.entry + ": " + error;
            continue;
        }
        loaded++;
        const PipelineLayout* layout = services.layouts.get({entry}, error);
        if (!layout) {
            if (firstError.empty()) firstError = item.library + "/" + item.entry + " layout: " + error;
        } else {
            layouts++;
        }
        if (entry->reflection.executionModel == 0) {
            vertex++;
            invariant += entry->finish.invariantMarked;
        }
        if (entry->reflection.executionModel == 5) compute++;
        if (entry->finish.powGuarded) guarded++;
        guards += entry->finish.powGuarded;
        baked += u32(entry->finish.bakedSamplers.size());
        bakedEntries += !entry->finish.bakedSamplers.empty();
        subgroup += entry->finish.requiredSubgroupSize != 0;
        float16 += entry->reflection.usesFloat16;
        u32 buffers = 0, textures = 0, samplers = 0, inputs = 0;
        for (const ReflectedBinding& binding : entry->reflection.bindings) {
            bindingsPerSet[binding.set]++;
            switch (binding.kind) {
                case DescriptorKind::UniformBuffer:
                case DescriptorKind::StorageBuffer:
                    buffers++;
                    break;
                case DescriptorKind::SampledImage:
                case DescriptorKind::StorageImage:
                case DescriptorKind::CombinedImageSampler:
                    textures++;
                    break;
                case DescriptorKind::Sampler:
                    samplers++;
                    break;
                case DescriptorKind::InputAttachment:
                    inputs++;
                    break;
            }
        }
        maxBuffers = std::max(maxBuffers, buffers);
        maxTextures = std::max(maxTextures, textures);
        maxSamplers = std::max(maxSamplers, samplers);
        maxInputs = std::max(maxInputs, inputs);
        maxSet = std::max(maxSet, entry->reflection.highestSet);
    }
    report.line(!items.empty() && loaded == items.size() && layouts == loaded, "shader library (all entries)",
                std::to_string(loaded) + " of " + std::to_string(items.size()) + " entries loaded finished, " +
                    std::to_string(layouts) + " single-stage pipeline layouts" +
                    (firstError.empty() ? "" : "; first: " + firstError));
    report.note("layouts", std::to_string(services.layouts.setLayoutCount()) + " distinct descriptor set layouts, " +
                               std::to_string(services.layouts.pipelineLayoutCount()) + " pipeline layouts, " +
                               std::to_string(services.samplers.count()) + " samplers");
    report.note("bindings per set",
                "set 0 " + std::to_string(bindingsPerSet[0]) + ", set 1 " + std::to_string(bindingsPerSet[1]) +
                    ", set 2 " + std::to_string(bindingsPerSet[2]) + ", set 3 " + std::to_string(bindingsPerSet[3]));
    const DeviceReport& device = services.context.report;
    report.line(maxSet < kDescriptorSetCount && maxSamplers <= device.maxSamplers &&
                    kDescriptorSetCount <= device.maxBoundDescriptorSets,
                "per-entry resources within the device",
                "at most " + std::to_string(maxBuffers) + " buffers, " + std::to_string(maxTextures) + " textures, " +
                    std::to_string(maxSamplers) + " samplers (limit " + std::to_string(device.maxSamplers) + "), " +
                    std::to_string(maxInputs) + " input attachment in one entry; highest set " +
                    std::to_string(maxSet));
    report.line(vertex > 0, "finishing step (as the build recorded it)",
                std::to_string(invariant) + " of " + std::to_string(vertex) +
                    " vertex stages Invariant (the rest flagged noinvariant), " + std::to_string(guards) +
                    " Pow guarded in " + std::to_string(guarded) + " entries, " + std::to_string(baked) +
                    " baked sampler uses in " + std::to_string(bakedEntries) + " entries, subgroup size requested by " +
                    std::to_string(subgroup) + ", Float16 in " + std::to_string(float16) + ", " +
                    std::to_string(compute) + " compute");
}

void checkComputePipelines(Report& report, Services& services, Uploader& uploader) {
    const Context& context = services.context;
    FunctionTable calls = context.functions;
    std::string error;
    // A pipeline for every compute entry the build has
    u32 made = 0, total = 0;
    std::string failure;
    for (const char* library : {"zd/lighting/lightCulling", "zd/lighting/lensFlare"}) {
        const fs::path directory = services.shaders.root() / library;
        if (!fs::exists(directory)) continue;
        for (const fs::directory_entry& file : fs::directory_iterator(directory)) {
            if (file.path().extension() != ".spv" || file.path().stem().string().rfind("cs_", 0) != 0) continue;
            total++;
            const ShaderEntry* entry = services.shaders.load(library, file.path().stem().string(), error);
            const PipelineLayout* layout = entry ? services.layouts.get({entry}, error) : nullptr;
            if (!layout) {
                failure = error;
                continue;
            }
            ComputePipelineDescription description;
            description.compute = entry;
            description.layout = layout;
            VkPipeline pipeline = createComputePipeline(services.context, services.cache.handle(), description, error);
            if (!pipeline) {
                failure = error;
                continue;
            }
            made++;
            calls.vkDestroyPipeline(context.device, pipeline, nullptr);
        }
    }
    const DeviceReport& device = context.report;
    const DeviceReport::SubgroupAccess access = device.subgroupAccess(32);
    const std::string range = std::to_string(device.minSubgroupSize) + ".." + std::to_string(device.maxSubgroupSize);
    if (access == DeviceReport::SubgroupAccess::Unavailable) {
        // The device cannot give the subgroup the kernel needs: the pipeline is refused with the reason, not made wrong
        report.line(total > 0 && made + 1 == total && failure.find("shared-memory") != std::string::npos,
                    "compute pipelines (subgroup 32)",
                    "the device has subgroup " + std::to_string(device.subgroupSize) + " (range " + range +
                        ") and cannot require 32: cs_cull_lights refused as designed; " + failure);
        return;
    }
    const std::string how =
        access == DeviceReport::SubgroupAccess::Required
            ? "asked for exactly (required subgroup size 32)"
            : "the device's own subgroup size (no stage may require one here: requiredSubgroupSizeStages " +
                  std::to_string(device.requiredSubgroupSizeStages) + ")";
    report.line(total > 0 && made == total, "compute pipelines (subgroup 32)",
                std::to_string(made) + " of " + std::to_string(total) +
                    " made; cs_cull_lights with a subgroup of 32: " + how + ", device range " + range +
                    (failure.empty() ? "" : "; " + failure));

    // The dispatch: a 64x64 depth picture is 4x4 tiles; 40 lights give two mask words per tile
    const ShaderEntry* shader = services.shaders.load("zd/lighting/lightCulling", "cs_cull_lights", error);
    const PipelineLayout* layout = shader ? services.layouts.get({shader}, error) : nullptr;
    if (!layout) {
        report.line(false, "cs_cull_lights dispatch", error);
        return;
    }
    ComputePipelineDescription description;
    description.compute = shader;
    description.layout = layout;
    VkPipeline pipeline = createComputePipeline(services.context, services.cache.handle(), description, error);
    if (!pipeline) {
        report.line(false, "cs_cull_lights dispatch", error);
        return;
    }
    const u32 extent = 64, tilesAcross = extent / 16, lights = 40, words = 2;
    const u32 maskWords = tilesAcross * tilesAcross * words;
    Image depth;
    Buffer bounds, masks, readback;
    bool ok = makeImage(services, extent, extent, VK_FORMAT_R32_SFLOAT,
                        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, depth) &&
              makeBuffer(services, lights * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                         MemoryUse::GpuOnly, bounds) &&
              makeBuffer(services, maskWords * 4,
                         VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                             VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                         MemoryUse::GpuOnly, masks) &&
              makeBuffer(services, maskWords * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::Readback, readback);
    std::string detail;
    bool correct = ok;
    // Case 1: no geometry (depth 1.0): every tile "nothing drawn", the masks are written zero over the 0xFFFFFFFF they held.
    // Case 2: geometry (depth 0.5) with culling off: every light in every tile, 40 bits of 64.
    for (int pass = 0; pass < 2 && ok; pass++) {
        std::vector<float> depthPixels(size_t(extent) * extent, pass == 0 ? 1.0f : 0.5f);
        std::vector<u32> start(maskWords, 0xFFFFFFFFu);
        std::vector<float> boundsData(lights * 4, 0.0f);
        struct Uniforms {
            float proj[4];
            float viewport[4];
            u32 counts[4];
        } uniforms = {{1.0f, 1.0f, 0.0f, 1.0f},
                      {float(extent), float(extent), 1.0f / extent, 1.0f / extent},
                      {lights, words, tilesAcross, 0}};
        const bool ran = runFrame(services, [&](Frame& frame) {
            if (!uploader.uploadImage(frame, depth, 0, 0, depthPixels.data(), depthPixels.size() * 4) ||
                !uploader.uploadBuffer(frame, bounds, 0, boundsData.data(), boundsData.size() * 4) ||
                !uploader.uploadBuffer(frame, masks, 0, start.data(), start.size() * 4))
                return false;
            services.tracker.use(depth.image, ImageUse::Sampled, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            services.tracker.useBuffer(bounds.buffer, BufferUse::StorageRead, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            services.tracker.useBuffer(masks.buffer, BufferUse::StorageReadWrite,
                                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
            services.tracker.flush(calls, frame.commands);
            VkDescriptorSet sets[kDescriptorSetCount] = {};
            u32 offset = 0;
            for (u32 set = 0; set < layout->setCount; set++) {
                if (!layout->sets[set].used()) continue;
                sets[set] = frame.descriptors.allocate(layout->sets[set].layout);
                DescriptorWriter writer(sets[set]);
                for (const LayoutBinding& binding : layout->sets[set].bindings) {
                    if (binding.kind == DescriptorKind::UniformBuffer) {
                        ConstantBlock block;
                        if (!frame.constants.write(&uniforms, sizeof uniforms, block, binding.blockSize)) return false;
                        offset = block.dynamicOffset;
                        writer.uniformBufferDynamic(binding.binding, frame.constants.buffer(), binding.blockSize);
                    } else if (binding.kind == DescriptorKind::StorageBuffer) {
                        writer.storageBuffer(binding.binding, binding.binding == 1 ? bounds.buffer : masks.buffer);
                    } else if (binding.kind == DescriptorKind::SampledImage) {
                        writer.sampledImage(binding.binding, depth.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                    }
                }
                writer.update(services.context);
            }
            calls.vkCmdBindPipeline(frame.commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
            for (u32 set = 0; set < layout->setCount; set++) {
                if (!sets[set]) continue;
                calls.vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout->layout, set, 1,
                                              &sets[set], set == 0 ? 1 : 0, &offset);
            }
            calls.vkCmdDispatch(frame.commands, tilesAcross, tilesAcross, 1);
            services.tracker.useBuffer(masks.buffer, BufferUse::TransferSource);
            services.tracker.useBuffer(readback.buffer, BufferUse::TransferDestination);
            services.tracker.flush(calls, frame.commands);
            const VkBufferCopy region{0, 0, maskWords * 4};
            calls.vkCmdCopyBuffer(frame.commands, masks.buffer, readback.buffer, 1, &region);
            return true;
        });
        services.allocator.invalidate(readback);
        const u32* result = static_cast<const u32*>(readback.mapped);
        u32 wrong = 0;
        for (u32 tile = 0; tile < tilesAcross * tilesAcross; tile++) {
            const u32 want0 = pass == 0 ? 0 : 0xFFFFFFFFu, want1 = pass == 0 ? 0 : 0xFFu;
            wrong += result[tile * 2] != want0;
            wrong += result[tile * 2 + 1] != want1;
        }
        correct = correct && ran && wrong == 0;
        detail += std::string(pass ? "; geometry, no culling: " : "no geometry: ") + std::to_string(wrong) + " of " +
                  std::to_string(maskWords) + " mask words wrong";
    }
    report.line(correct, "cs_cull_lights dispatch (subgroup 32)",
                std::to_string(tilesAcross * tilesAcross) + " tiles, " + std::to_string(lights) + " lights; " +
                    (ok ? detail : "cannot make the resources"));
    dropImage(services, depth);
    dropBuffer(services, bounds);
    dropBuffer(services, masks);
    dropBuffer(services, readback);
    calls.vkDestroyPipeline(context.device, pipeline, nullptr);
}

void checkPipelineCache(Report& report, Services& services, const fs::path& file) {
    const PipelineCacheStatus first = services.cache.status();
    const bool saved = services.cache.save();
    const PipelineCacheStatus after = services.cache.status();
    // A second cache made from the file the first just saved takes the driver's blob
    PipelineCache second;
    const bool made = second.create(services.context, file);
    const PipelineCacheStatus status = second.status();
    report.line(saved && made && status.loaded && status.loadedBytes == after.savedBytes && after.savedBytes > 0,
                "pipeline cache (persisted)",
                "this run " +
                    std::string(first.loaded
                                    ? "loaded " + std::to_string(first.loadedBytes) + " bytes"
                                    : "started empty" + (first.rejected.empty() ? "" : " (" + first.rejected + ")")) +
                    ", saved " + std::to_string(after.savedBytes) + " bytes to " + file.string() +
                    "; a second cache read " + std::to_string(status.loadedBytes) + " bytes back");
    second.destroy();
}

}  // namespace Host::Render::Vulkan::Spike
