#include "Render/Vulkan/Passes/Runtime.h"
#include <algorithm>
#include <cstring>

using namespace Host::Render::Vulkan;
namespace {
using Attachment = MTLRenderPassDescriptor::Attachment;
const Attachment& firstTarget(const MTLRenderPassDescriptor& pass) {
    if (pass.colorAttachments[0].texture) return pass.colorAttachments[0];
    return pass.depthAttachment.texture ? pass.depthAttachment : pass.stencilAttachment;
}
VkExtent2D extent(const MTLRenderPassDescriptor& pass) {
    auto& target = firstTarget(pass);
    if (!target.texture) fail("empty render pass");
    return {std::max(1u, target.texture->width >> target.level), std::max(1u, target.texture->height >> target.level)};
}
VkFormat formatOf(const Attachment& a) { return a.texture ? a.texture->image.format : VK_FORMAT_UNDEFINED; }
VkPipeline variant(MTLRenderPipelineState& p, const MTLRenderPipelineState::Key& key) {
    auto& r = runtime();
    std::lock_guard lock(p.variantMutex);
    auto& handle = p.variants[key];
    if (handle) return handle;
    GraphicsPipelineDescription d;
    d.vertex = p.vertexFunction->entry;
    d.layout = p.layout;
    d.topology = VkPrimitiveTopology(key[0]);
    d.wireframe = key[1];
    d.vertexSpecialization = p.vertexFunction->constants;
    if (p.fragmentFunction) {
        d.fragment = p.fragmentFunction->entry;
        d.fragmentSpecialization = p.fragmentFunction->constants;
    }
    d.depthFormat = VkFormat(key[2]);
    d.stencilFormat = VkFormat(key[3]);
    for (u32 i = 0; i < 32; i++) {
        auto& attr = p.vertexDescriptor.attributes[i];
        auto& layout = p.vertexDescriptor.layouts[i];
        if (attr.format) d.vertexAttributes.push_back({i, attr.bufferIndex, attr.format, attr.offset});
        if (layout.stride) d.vertexBindings.push_back({i, layout.stride, VK_VERTEX_INPUT_RATE_VERTEX});
    }
    // The FIRe specialization constants can turn these inputs off. Vulkan
    // still requires matching declarations for the unspecialized interface.
    if (d.vertex->library == "material/G0/basic_Rendering") {
        for (u32 i : {1u, 2u}) {
            if (!p.vertexDescriptor.attributes[i].format)
                d.vertexAttributes.push_back({i, 0, VK_FORMAT_R32G32_SFLOAT, 0});
        }
    }
    for (u32 i = 0; i < 8; i++) {
        if (!key[4 + i]) break;
        d.colorFormats.push_back(VkFormat(key[4 + i]));
        auto& c = p.colorAttachments[i];
        BlendState blend{
            c.blendingEnabled,        c.sourceRGBBlendFactor,        c.destinationRGBBlendFactor, c.rgbBlendOperation,
            c.sourceAlphaBlendFactor, c.destinationAlphaBlendFactor, c.alphaBlendOperation,       c.writeMask};
        if (d.fragment && (d.fragment->name == "ps_RenderBloom3D" || d.fragment->name == "ps_LdrBloomComposite")) {
            blend.enable = true;
            blend.sourceColor = blend.destinationColor = blend.sourceAlpha = blend.destinationAlpha =
                VK_BLEND_FACTOR_ONE;
        }
        d.blends.push_back(blend);
    }
    std::string error;
    handle = createGraphicsPipeline(r.context, r.cache.handle(), d, error);
    if (!handle) fail(d.vertex->library + "/" + d.vertex->name + ": " + error);
    return handle;
}
VkBuffer dataBuffer(const PassBindings::Slot& slot, VkDeviceSize& offset) {
    auto& r = runtime();
    if (slot.constant.pointer) {
        offset = slot.constant.dynamicOffset;
        return r.frame->constants.buffer();
    }
    auto b = slot.buffer ? slot.buffer : r.zero;
    r.hold(b);
    offset = slot.offset;

    return b->allocation.buffer;
}
void bind(const PipelineLayout& layout, PassBindings& first, PassBindings* fragment = nullptr) {
    auto& r = runtime();
    auto point = fragment ? VK_PIPELINE_BIND_POINT_GRAPHICS : VK_PIPELINE_BIND_POINT_COMPUTE;
    for (u32 set = 0; set < layout.setCount; set++) {
        auto& group = layout.sets[set];
        if (!group.used()) continue;
        auto& writer = r.writer;
        auto& offsets = r.offsets;
        offsets.clear();
        for (auto& b : group.bindings) {
            u32 i = b.binding;
            if (i + b.count > 64) fail("binding outside the pass slots");
            auto& slots = (fragment && (b.stages & VK_SHADER_STAGE_FRAGMENT_BIT)) ? *fragment : first;
            auto stages = fragment ? VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT : VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            switch (b.kind) {
                case DescriptorKind::UniformBuffer:
                case DescriptorKind::StorageBuffer: {
                    auto& slot = slots.buffers[i];
                    VkDeviceSize offset = 0;
                    auto buffer = dataBuffer(slot, offset);
                    auto size = slot.constant.pointer
                                    ? slot.constant.range
                                    : (slot.buffer ? slot.buffer->allocation.size - offset : r.zero->allocation.size);
                    if (b.kind == DescriptorKind::UniformBuffer) {
                        writer.uniformBufferDynamic(i, buffer,
                                                    std::min<VkDeviceSize>(size, b.blockSize ? b.blockSize : size));
                        offsets.push_back(u32(offset));
                    } else {
                        if (slot.buffer)
                            r.tracker.useBuffer(
                                buffer, b.readOnly ? BufferUse::StorageRead : BufferUse::StorageReadWrite, stages);
                        writer.storageBuffer(i, buffer, offset, size);
                    }
                    break;
                }
                case DescriptorKind::Sampler:
                    if (!b.bakedSampler) writer.sampler(i, (slots.samplers[i] ? slots.samplers[i] : r.linear)->handle);
                    break;
                case DescriptorKind::SampledImage:
                case DescriptorKind::StorageImage:
                    for (u32 j = 0; j < b.count; j++) {
                        auto t = slots.textures[i + j];
                        if (!t) t = (i == 8 && b.count == 10) ? r.cube : r.white;
                        r.hold(t);
                        t->upload();
                        auto& im = t->image;
                        bool storage = b.kind == DescriptorKind::StorageImage;
                        r.tracker.use(im.image, storage ? ImageUse::StorageWrite : ImageUse::Sampled, stages);
                        if (storage)
                            writer.storageImage(i, im.view);
                        else
                            writer.sampledImage(i, im.depthView ? im.depthView : im.view,
                                                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, j);
                    }
                    break;
                default:
                    fail("unhandled shader descriptor");
            }
        }
        auto descriptor = writer.resolve(r.frame->descriptors, group.layout);
        if (!descriptor) fail("descriptor pool exhausted");
        r.vk().vkCmdBindDescriptorSets(r.cmd(), point, layout.layout, set, 1, &descriptor, u32(offsets.size()),
                                       offsets.data());
    }
    r.flush();
}
}  // namespace
id<MTLRenderPipelineState> MTLDevice::newRenderPipelineStateWithDescriptor(const MTLRenderPipelineDescriptor& d, int*) {
    auto& r = runtime();
    auto p = makeObject<MTLRenderPipelineState>();
    static_cast<MTLRenderPipelineDescriptor&>(*p) = d;
    std::vector<const ShaderEntry*> stages{d.vertexFunction->entry};
    if (d.fragmentFunction) stages.push_back(d.fragmentFunction->entry);
    std::string error;
    p->layout = r.layouts.get(stages, error);
    if (!p->layout) fail(error);
    // Some overlays only specify the destination format at draw time.
    if (d.colorAttachments[0].pixelFormat || d.depthAttachmentPixelFormat || d.stencilAttachmentPixelFormat)
        r.prewarm(p);
    return p;
}
// Compile the usual triangle list with the declared attachments while the
// scene loads. A draw can build any other variant without waiting on the queue.
void Runtime::prewarm(const id<MTLRenderPipelineState>& pipeline) {
    std::lock_guard lock(warmMutex);
    if (!compiler.joinable()) {
        stopping = false;
        compiler = std::thread([this] {
            for (;;) {
                id<MTLRenderPipelineState> p;
                {
                    std::unique_lock guard(warmMutex);
                    warmReady.wait(guard, [this] { return stopping || !pendingPipelines.empty(); });
                    if (stopping) return;
                    p = std::move(pendingPipelines.front());
                    pendingPipelines.pop_front();
                }
                if (p.retainCount() == 1) continue;
                MTLRenderPipelineState::Key key{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0,
                                                p->depthAttachmentPixelFormat ? u32(depthFormat()) : 0,
                                                p->stencilAttachmentPixelFormat ? u32(depthFormat()) : 0};
                for (u32 i = 0; i < 8; ++i) key[4 + i] = p->colorAttachments[i].pixelFormat;
                try {
                    variant(*p, key);
                } catch (const std::exception& e) {
                    // A real draw retries with its actual attachments and propagates any failure.
                    LOG_INFO("Vulkan pipeline prewarm skipped: %s", e.what());
                }
            }
        });
    }
    pendingPipelines.push_back(pipeline);
    warmReady.notify_one();
}
void Runtime::stopCompiler() {
    if (!compiler.joinable()) return;
    {
        std::lock_guard lock(warmMutex);
        stopping = true;
    }
    warmReady.notify_one();
    compiler.join();
    pendingPipelines.clear();
}
MTLRenderPipelineState::~MTLRenderPipelineState() {
    auto& r = runtime();
    for (auto& [key, handle] : variants) r.vk().vkDestroyPipeline(r.context.device, handle, nullptr);
}
id<MTLComputePipelineState> MTLDevice::newComputePipelineStateWithFunction(id<MTLFunction> f, int*) {
    auto& r = runtime();
    auto p = makeObject<MTLComputePipelineState>();
    p->function = f;
    std::string error;
    p->layout = r.layouts.get({f->entry}, error);
    if (!p->layout) fail(error);
    p->pipeline = createComputePipeline(r.context, r.cache.handle(), {f->entry, p->layout, f->constants}, error);
    if (!p->pipeline) fail(error);
    return p;
}
MTLComputePipelineState::~MTLComputePipelineState() {
    auto& r = runtime();
    if (pipeline) r.vk().vkDestroyPipeline(r.context.device, pipeline, nullptr);
}
void PassBindings::setBytes(const void* data, size_t n, u32 i) {
    auto& r = runtime();
    ++r.counts.bytesBinds;
    auto& slot = buffers[i];
    slot = {};
    if (!r.frame->constants.write(data, u32(n), slot.constant, (u32(n) + 15) & ~15u))
        slot.buffer = r.device->newBufferWithBytes(data, n, 0);
}
id<MTLRenderCommandEncoder> MTLCommandBuffer::renderCommandEncoderWithDescriptor(const MTLRenderPassDescriptor& d) {
    auto encoder = makeObject<MTLRenderCommandEncoder>();
    encoder->pass = d;
    auto size = extent(d);
    encoder->state = fullScreenState(size.width, size.height);
    ++runtime().counts.renderPasses;
    return encoder;
}
void MTLRenderCommandEncoder::setViewport(MTLViewport v) {
    state.viewport = {float(v.x),       float(v.y + v.height), float(v.width),
                      -float(v.height), float(v.znear),        float(v.zfar)};
}
void MTLRenderCommandEncoder::setScissorRect(MTLScissorRect s) {
    state.scissor = {{int(s.x), int(s.y)}, {u32(s.width), u32(s.height)}};
}
void MTLRenderCommandEncoder::setDepthStencilState(id<MTLDepthStencilState> value) {
    auto d = value ? static_cast<const MTLDepthStencilDescriptor&>(*value) : MTLDepthStencilDescriptor{};
    state.depthTest =
        pass.depthAttachment.texture && (d.depthWriteEnabled || d.depthCompareFunction != VK_COMPARE_OP_ALWAYS);
    state.depthWrite = state.depthTest && d.depthWriteEnabled;
    state.depthCompare = d.depthCompareFunction;
    state.stencilTest = pass.stencilAttachment.texture && bool(value);
    auto face = [](StencilFaceState& to, const MTLStencilDescriptor& from) {
        to = {from.stencilFailureOperation,
              from.depthStencilPassOperation,
              from.depthFailureOperation,
              from.stencilCompareFunction,
              from.readMask,
              from.writeMask,
              to.reference};
    };
    face(state.front, d.frontFaceStencil);
    face(state.back, d.backFaceStencil);
    ++runtime().counts.depthStencilStates;
}
void MTLRenderCommandEncoder::begin() {
    if (rendering) return;
    auto& r = runtime();
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent = extent(pass);
    info.layerCount = 1;
    VkRenderingAttachmentInfo colors[8]{}, depth{}, stencil{};
    auto set = [&](VkRenderingAttachmentInfo& out, const Attachment& a, bool ds) {
        auto& t = a.texture;
        r.hold(t);
        out.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        out.imageView = t->attachment(a.slice, a.level);
        out.imageLayout =
            ds ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        out.loadOp = started ? VK_ATTACHMENT_LOAD_OP_LOAD : a.loadAction;
        out.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (ds)
            out.clearValue.depthStencil = {float(a.clearDepth), a.clearStencil};
        else
            out.clearValue.color = a.clearColor;
        r.tracker.use(t->image.image, ds ? ImageUse::DepthStencilAttachment : ImageUse::ColorAttachment, 0,
                      {a.level, 1, a.slice, 1});
    };
    for (auto& a : pass.colorAttachments) {
        if (!a.texture) break;
        set(colors[info.colorAttachmentCount++], a, false);
    }
    info.pColorAttachments = colors;
    if (pass.depthAttachment.texture) {
        set(depth, pass.depthAttachment, true);
        info.pDepthAttachment = &depth;
    }
    if (pass.stencilAttachment.texture) {
        if (pass.depthAttachment.texture) {
            stencil = depth;
            stencil.loadOp = started ? VK_ATTACHMENT_LOAD_OP_LOAD : pass.stencilAttachment.loadAction;
            stencil.clearValue.depthStencil.stencil = pass.stencilAttachment.clearStencil;
        } else
            set(stencil, pass.stencilAttachment, true);
        info.pStencilAttachment = &stencil;
    }
    r.flush();
    r.vk().vkCmdBeginRendering(r.cmd(), &info);
    started = rendering = true;
    r.active = this;
}
void MTLRenderCommandEncoder::prepare(VkPrimitiveTopology topology) {
    auto& r = runtime();
    if (!pipeline) fail("draw without pipeline");
    r.hold(pipeline);
    MTLRenderPipelineState::Key key{u32(topology), u32(lines), u32(formatOf(pass.depthAttachment)),
                                    u32(formatOf(pass.stencilAttachment))};
    for (u32 i = 0; i < 8; ++i) key[4 + i] = formatOf(pass.colorAttachments[i]);
    auto handle = variant(*pipeline, key);
    // Snapshot a target before sampling it. The shaft composite reads the previous
    // colour. Fog reads scene depth while testing the same image's stencil.
    for (auto& b : pipeline->layout->sets[1].bindings) {
        u32 i = b.binding;
        bool shaft = i == 15 && pipeline->fragmentFunction && pipeline->fragmentFunction->name == "ps_MulConst_Shaft";
        auto src = shaft ? pass.colorAttachments[0].texture : fragment.textures[i];
        if (!src || (!shaft && src != pass.depthAttachment.texture && src != pass.stencilAttachment.texture)) continue;
        if (!started) begin();
        r.pause();
        auto& copy = src->snapshot;
        if (!copy) copy = r.device->newTextureWithDescriptor(*src);
        MTLBlitCommandEncoder{}.copyFromTexture(src, copy);
        fragment.textures[i] = copy;
    }
    bind(*pipeline->layout, vertex, &fragment);
    begin();
    const bool first = !bound;
    if (bound != handle) {
        r.vk().vkCmdBindPipeline(r.cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, handle);
        bound = handle;
        ++r.counts.pipelineStates;
    }
    for (u32 i = 0; i < 32; i++)
        if (pipeline->vertexDescriptor.layouts[i].stride) {
            VkDeviceSize offset;
            auto buffer = dataBuffer(vertex.buffers[i], offset);
            if (buffer != boundBuffers[i] || offset != boundOffsets[i]) {
                r.vk().vkCmdBindVertexBuffers(r.cmd(), i, 1, &buffer, &offset);
                boundBuffers[i] = buffer;
                boundOffsets[i] = offset;
            }
        }
    applyDynamicState(r.vk(), r.cmd(), state, first ? nullptr : &applied);
    applied = state;
    ++r.counts.draws;
}
void MTLRenderCommandEncoder::drawPrimitives(VkPrimitiveTopology type, u32 start, u32 count, u32 instances) {
    prepare(type);
    auto& r = runtime();
    r.vk().vkCmdDraw(r.cmd(), count, instances, start, 0);
    r.counts.triangles += (type == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP ? count - 2 : count / 3) * instances;
}
void MTLRenderCommandEncoder::drawIndexedPrimitives(VkPrimitiveTopology type, u32 count, VkIndexType idx,
                                                    id<MTLBuffer> b, size_t off, u32 instances, int base, u32 first) {
    prepare(type);
    auto& r = runtime();
    r.hold(b);
    r.vk().vkCmdBindIndexBuffer(r.cmd(), b->allocation.buffer, off, idx);
    r.vk().vkCmdDrawIndexed(r.cmd(), count, instances, 0, base, first);
    r.counts.triangles += count / 3 * instances;
}
void MTLRenderCommandEncoder::endEncoding() {
    if (!started) begin();
    runtime().pause();
}
void MTLComputeCommandEncoder::dispatchThreads(MTLSize grid, MTLSize group) {
    dispatchThreadgroups({(grid.width + group.width - 1) / group.width, (grid.height + group.height - 1) / group.height,
                          (grid.depth + group.depth - 1) / group.depth},
                         group);
}
void MTLComputeCommandEncoder::dispatchThreadgroups(MTLSize grid, MTLSize) {
    auto& r = runtime();
    r.pause();
    r.hold(pipeline);
    bind(*pipeline->layout, *this);
    r.vk().vkCmdBindPipeline(r.cmd(), VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->pipeline);
    r.vk().vkCmdDispatch(r.cmd(), grid.width, grid.height, grid.depth);
    ++r.counts.computePasses;
    ++r.counts.dispatches;
}
