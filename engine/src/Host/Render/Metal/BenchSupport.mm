// What the benchmark runs need of the renderer (tools/perf_bench.py, docs/performance_report.md):
// offscreen frames paced like the window's, the draw counters, and the GPU resources' sizes.
// Nothing here is part of a frame of the game; a run that doesn't ask for it never reaches it.
//
// Three parts, all members of Renderer:
//   the offscreen frames   a frame into a texture instead of a window's drawable, three in flight like the drawables,
//                          with the GPU time of each (submitOffscreenFrame and its neighbours);
//   the draw counters      Metal's command buffer, encoder and device classes are swizzled at run time (the selectors
//                          are replaced by blocks that count the call and call the method the class had), so that a
//                          run can tell its draws, state sets and bindings, and which of them set what the encoder
//                          already had (enableDrawCounters, drawCounters, resetDrawCounters);
//   the GPU resources      the sizes of the textures, meshes and render targets (resourceStats).
// The swizzled selectors and the Objective-C runtime calls are Metal's own and are kept character for character.

#include "Render/Renderer.h"

#import <Metal/Metal.h>
#import <objc/runtime.h>

#include <atomic>
#include <thread>
#include <chrono>
#include <mutex>
#include <set>

#include "Gear/Perf.h"
#include "Platform/Platform.h"
#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

namespace {

// ---- the offscreen frames -------------------------------------------------------------------

// The window keeps three drawables: nextDrawable returns once one of them is free
constexpr u64 kDrawablesInFlight = 3;

// The clear colour of the offscreen pass, the grey the window's pass is cleared to (app.mm)
constexpr f64 kOffscreenClearGrey = 0.10;

constexpr f64 kMicrosecondsPerSecond = 1e6;
constexpr f64 kMicrosecondsPerMillisecond = 1000.0;

std::atomic<u64> gpuMicroseconds{0};  // the offscreen frames' GPU time so far (in microseconds)
std::atomic<u64> gpuFrames{0};

// ---- the draw counters ----------------------------------------------------------------------

// The slots an encoder's bindings are tracked for: a bind at a slot past it is counted but not compared [I] (the
// renderer binds in the low slots)
constexpr NSUInteger kTrackedSlots = 32;

// A triangle list takes 3 vertices a triangle; a strip takes 2 to start and one more for each
constexpr NSUInteger kVerticesPerTriangle = 3;
constexpr NSUInteger kStripStartVertices = 2;

// The bloom chain of the renderer (RendererImpl.h: bloomRT)
constexpr int kBloomTargets = 3;

using PrimitiveType = MTLPrimitiveType;
using IndexType = MTLIndexType;

}  // namespace

f64 Renderer::submitOffscreenFrame(u32 width, u32 height,
                                   const std::function<void(const Platform::FrameTarget&)>& encode) {
    Impl& renderer = *impl_;

    // The window's frame is an autorelease pool (Platform/MacOS/App.mm): what the encoding makes and drops
    // goes when the frame's encoding ends
    @autoreleasepool {
        const size_t slot = size_t(renderer.benchFrames % kDrawablesInFlight);
        f64 waitMs = 0;

        // The window's nextDrawable returns once one of its three drawables is free: the frame three
        // back must have completed
        if (id<MTLCommandBuffer> old = renderer.benchFlight[slot]) {
            const auto start = std::chrono::steady_clock::now();
            [old waitUntilCompleted];
            waitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            renderer.benchFlight[slot] = nil;
            if (Gear::perf::enabled()) Gear::perf::current[Gear::perf::kDrawableWait] += waitMs;
        }

        id<MTLTexture> target = renderer.benchTargets[slot];
        if (!target || target.width != width || target.height != height) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];
            descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            descriptor.storageMode = MTLStorageModePrivate;
            target = [renderer.device newTextureWithDescriptor:descriptor];
            renderer.benchTargets[slot] = target;
        }

        // The pass the window gives the renderer (app.mm): the drawable, cleared to grey
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor =
            MTLClearColorMake(kOffscreenClearGrey, kOffscreenClearGrey, kOffscreenClearGrey, 1);

        id<MTLCommandBuffer> commandBuffer = [renderer.queue commandBuffer];
        {
            Gear::perf::Scope scope(Gear::perf::kRenderEncode);
            Platform::FrameTarget frameTarget;
            frameTarget.commandBuffer = {(__bridge void*)commandBuffer};
            frameTarget.pass = {(__bridge void*)pass};
            frameTarget.format = kColorFormat;
            frameTarget.width = width;
            frameTarget.height = height;
            frameTarget.clearColor[0] = frameTarget.clearColor[1] = frameTarget.clearColor[2] =
                f32(kOffscreenClearGrey);
            encode(frameTarget);
        }

        // The frame's time on the GPU (start of its first pass to the end of its last, from the command buffer),
        // which needs no counters and so doesn't perturb the frame (ZD_PROFILE's per-pass table does)
        [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> done) {
          const f64 gpuSeconds = done.GPUEndTime - done.GPUStartTime;
          gpuMicroseconds.fetch_add(u64(gpuSeconds * kMicrosecondsPerSecond), std::memory_order_relaxed);
          gpuFrames.fetch_add(1, std::memory_order_relaxed);
        }];

        {
            Gear::perf::Scope scope(Gear::perf::kPresentCommit);
            [commandBuffer commit];
        }

        renderer.benchFlight[slot] = commandBuffer;
        renderer.benchFrames++;
        return waitMs;
    }
}

f64 Renderer::offscreenGpuMs() const {
    const u64 frames = gpuFrames.load();
    return frames ? f64(gpuMicroseconds.load()) / kMicrosecondsPerMillisecond / f64(frames) : 0.0;
}

void Renderer::resetOffscreenGpu() {
    gpuMicroseconds = 0;
    gpuFrames = 0;
}

void Renderer::finishOffscreenFrames() {
    for (id<MTLCommandBuffer> commandBuffer : impl_->benchFlight)
        if (commandBuffer) [commandBuffer waitUntilCompleted];

    // (a capture's PNG is written in the completion handler, which runs just after the wait returns)
    while (impl_->captureWrites.load() != 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// ---- the draw counters ----------------------------------------------------------------------

namespace {

struct Counters {
    std::atomic<u64> renderPasses{0};
    std::atomic<u64> computePasses{0};
    std::atomic<u64> blitPasses{0};
    std::atomic<u64> draws{0};
    std::atomic<u64> triangles{0};
    std::atomic<u64> dispatches{0};
    std::atomic<u64> pipelineStates{0};
    std::atomic<u64> depthStencilStates{0};
    std::atomic<u64> textureBinds{0};
    std::atomic<u64> bufferBinds{0};
    std::atomic<u64> bytesBinds{0};
    std::atomic<u64> samplerBinds{0};
    std::atomic<u64> bufferCreates{0};
    std::atomic<u64> bufferCreateBytes{0};
    std::atomic<u64> textureCreates{0};

    // Calls that set what the encoder already had (the same pipeline, depth state, texture or buffer as the last set
    // on that encoder and slot): what a state cache would skip
    std::atomic<u64> pipelineRedundant{0};
    std::atomic<u64> depthStencilRedundant{0};
    std::atomic<u64> textureRedundant{0};
    std::atomic<u64> bufferRedundant{0};
} gCounters;

// What the encoder being written last set (the frame is encoded on one thread, one encoder at a time)
// (addresses, not references: the counters must not keep a texture alive)
struct LastSetState {
    const void* encoder = nullptr;
    const void* pipeline = nullptr;
    const void* depthStencil = nullptr;
    const void* vertexTexture[kTrackedSlots] = {};
    const void* fragmentTexture[kTrackedSlots] = {};
    const void* vertexBuffer[kTrackedSlots] = {};
    const void* fragmentBuffer[kTrackedSlots] = {};
    NSUInteger vertexOffset[kTrackedSlots] = {};
    NSUInteger fragmentOffset[kTrackedSlots] = {};
};

thread_local LastSetState gState;

const void* addressOf(id object) { return (__bridge const void*)object; }

LastSetState& stateOf(id encoder) {
    if (gState.encoder != addressOf(encoder)) {
        gState = LastSetState{};
        gState.encoder = addressOf(encoder);
    }

    return gState;
}

std::mutex gHookMutex;
std::set<Class> gHooked;

void add(std::atomic<u64>& counter, u64 amount = 1) { counter.fetch_add(amount, std::memory_order_relaxed); }

u64 trianglesOf(PrimitiveType type, NSUInteger vertexCount, NSUInteger instances) {
    if (type == MTLPrimitiveTypeTriangle) return u64(vertexCount / kVerticesPerTriangle) * instances;
    if (type == MTLPrimitiveTypeTriangleStrip) {
        return (vertexCount >= kStripStartVertices ? u64(vertexCount - kStripStartVertices) : 0) * instances;
    }

    return 0;
}

// Puts `block` in front of the class's selector, calling the method the class had.
void wrap(Class targetClass, SEL selector, id (^make)(IMP original)) {
    Method method = class_getInstanceMethod(targetClass, selector);
    if (!method) return;

    IMP original = method_getImplementation(method);
    IMP replacement = imp_implementationWithBlock(make(original));
    class_replaceMethod(targetClass, selector, replacement, method_getTypeEncoding(method));
}

// The render encoder's hooks, in five groups: the draws, the pipeline and depth-stencil sets, the texture binds, the
// buffer binds, the inline bytes and sampler binds. Kept whole: cut into one function a group, the compiled function
// has another stack frame (the compare with the code before is not identical).
void hookRenderEncoder(Class encoderClass) {
    // The draws: each counts the draw and its triangles
    wrap(encoderClass, @selector(drawPrimitives:vertexStart:vertexCount:), ^id(IMP original) {
      return ^(id self, PrimitiveType type, NSUInteger vertexStart, NSUInteger vertexCount) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(type, vertexCount, 1));
        ((void (*)(id, SEL, PrimitiveType, NSUInteger, NSUInteger))original)(
            self, @selector(drawPrimitives:vertexStart:vertexCount:), type, vertexStart, vertexCount);
      };
    });

    wrap(encoderClass, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:), ^id(IMP original) {
      return ^(id self, PrimitiveType type, NSUInteger vertexStart, NSUInteger vertexCount, NSUInteger instances) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(type, vertexCount, instances));
        ((void (*)(id, SEL, PrimitiveType, NSUInteger, NSUInteger, NSUInteger))original)(
            self, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:), type, vertexStart, vertexCount,
            instances);
      };
    });

    wrap(encoderClass, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:),
         ^id(IMP original) {
           return ^(id self, PrimitiveType type, NSUInteger vertexStart, NSUInteger vertexCount, NSUInteger instances,
                    NSUInteger baseInstance) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(type, vertexCount, instances));
             ((void (*)(id, SEL, PrimitiveType, NSUInteger, NSUInteger, NSUInteger, NSUInteger))original)(
                 self, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:), type, vertexStart,
                 vertexCount, instances, baseInstance);
           };
         });

    wrap(encoderClass, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:),
         ^id(IMP original) {
           return ^(id self, PrimitiveType type, NSUInteger indexCount, IndexType indexType, id<MTLBuffer> indexBuffer,
                    NSUInteger indexBufferOffset) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(type, indexCount, 1));
             ((void (*)(id, SEL, PrimitiveType, NSUInteger, IndexType, id, NSUInteger))original)(
                 self, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:), type,
                 indexCount, indexType, indexBuffer, indexBufferOffset);
           };
         });

    wrap(encoderClass,
         @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:),
         ^id(IMP original) {
           return ^(id self, PrimitiveType type, NSUInteger indexCount, IndexType indexType, id<MTLBuffer> indexBuffer,
                    NSUInteger indexBufferOffset, NSUInteger instances) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(type, indexCount, instances));
             ((void (*)(id, SEL, PrimitiveType, NSUInteger, IndexType, id, NSUInteger, NSUInteger))original)(
                 self,
                 @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:),
                 type, indexCount, indexType, indexBuffer, indexBufferOffset, instances);
           };
         });

    wrap(encoderClass,
         @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:
                   baseInstance:),
         ^id(IMP original) {
           return ^(id self, PrimitiveType type, NSUInteger indexCount, IndexType indexType, id<MTLBuffer> indexBuffer,
                    NSUInteger indexBufferOffset, NSUInteger instances, NSInteger baseVertex, NSUInteger baseInstance) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(type, indexCount, instances));
             ((void (*)(id, SEL, PrimitiveType, NSUInteger, IndexType, id, NSUInteger, NSUInteger, NSInteger,
                        NSUInteger))original)(self,
                                              @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:
                                                        indexBufferOffset:instanceCount:baseVertex:baseInstance:),
                                              type, indexCount, indexType, indexBuffer, indexBufferOffset, instances,
                                              baseVertex, baseInstance);
           };
         });

    // The pipeline and depth-stencil sets: counted, and counted again when the encoder already had it
    wrap(encoderClass, @selector(setRenderPipelineState:), ^id(IMP original) {
      return ^(id self, id state) {
        add(gCounters.pipelineStates);
        LastSetState& lastSet = stateOf(self);
        if (lastSet.pipeline == addressOf(state)) add(gCounters.pipelineRedundant);
        lastSet.pipeline = addressOf(state);
        ((void (*)(id, SEL, id))original)(self, @selector(setRenderPipelineState:), state);
      };
    });

    wrap(encoderClass, @selector(setDepthStencilState:), ^id(IMP original) {
      return ^(id self, id state) {
        add(gCounters.depthStencilStates);
        LastSetState& lastSet = stateOf(self);
        if (lastSet.depthStencil == addressOf(state)) add(gCounters.depthStencilRedundant);
        lastSet.depthStencil = addressOf(state);
        ((void (*)(id, SEL, id))original)(self, @selector(setDepthStencilState:), state);
      };
    });

    // The texture binds, vertex and fragment: counted, and counted again when the slot had that texture
    for (int fragment = 0; fragment < 2; fragment++) {
        const SEL selector = fragment ? @selector(setFragmentTexture:atIndex:) : @selector(setVertexTexture:atIndex:);
        wrap(encoderClass, selector, ^id(IMP original) {
          return ^(id self, id texture, NSUInteger index) {
            add(gCounters.textureBinds);
            if (index < kTrackedSlots) {
                LastSetState& lastSet = stateOf(self);
                const void*& lastTexture = fragment ? lastSet.fragmentTexture[index] : lastSet.vertexTexture[index];
                if (lastTexture == addressOf(texture)) add(gCounters.textureRedundant);
                lastTexture = addressOf(texture);
            }

            ((void (*)(id, SEL, id, NSUInteger))original)(self, selector, texture, index);
          };
        });
    }

    // The buffer binds, vertex and fragment: counted, and counted again when the slot had that buffer at that offset
    for (int fragment = 0; fragment < 2; fragment++) {
        const SEL selector =
            fragment ? @selector(setFragmentBuffer:offset:atIndex:) : @selector(setVertexBuffer:offset:atIndex:);
        wrap(encoderClass, selector, ^id(IMP original) {
          return ^(id self, id buffer, NSUInteger offset, NSUInteger index) {
            add(gCounters.bufferBinds);
            if (index < kTrackedSlots) {
                LastSetState& lastSet = stateOf(self);
                const void*& lastBuffer = fragment ? lastSet.fragmentBuffer[index] : lastSet.vertexBuffer[index];
                NSUInteger& lastOffset = fragment ? lastSet.fragmentOffset[index] : lastSet.vertexOffset[index];
                if (lastBuffer == addressOf(buffer) && lastOffset == offset) add(gCounters.bufferRedundant);
                lastBuffer = addressOf(buffer);
                lastOffset = offset;
            }

            ((void (*)(id, SEL, id, NSUInteger, NSUInteger))original)(self, selector, buffer, offset, index);
          };
        });
    }

    // The inline bytes and the sampler binds: counted only
    for (SEL selector : { @selector(setVertexBytes:length:atIndex:), @selector(setFragmentBytes:length:atIndex:) }) {
        wrap(encoderClass, selector, ^id(IMP original) {
          return ^(id self, const void* bytes, NSUInteger length, NSUInteger index) {
            add(gCounters.bytesBinds);
            ((void (*)(id, SEL, const void*, NSUInteger, NSUInteger))original)(self, selector, bytes, length, index);
          };
        });
    }

    for (SEL selector : { @selector(setVertexSamplerState:atIndex:), @selector(setFragmentSamplerState:atIndex:) }) {
        wrap(encoderClass, selector, ^id(IMP original) {
          return ^(id self, id sampler, NSUInteger index) {
            add(gCounters.samplerBinds);
            ((void (*)(id, SEL, id, NSUInteger))original)(self, selector, sampler, index);
          };
        });
    }
}

void hookComputeEncoder(Class encoderClass) {
    wrap(encoderClass, @selector(dispatchThreadgroups:threadsPerThreadgroup:), ^id(IMP original) {
      return ^(id self, MTLSize threadgroups, MTLSize threadsPerThreadgroup) {
        add(gCounters.dispatches);
        ((void (*)(id, SEL, MTLSize, MTLSize))original)(self, @selector(dispatchThreadgroups:threadsPerThreadgroup:),
                                                        threadgroups, threadsPerThreadgroup);
      };
    });

    wrap(encoderClass, @selector(dispatchThreads:threadsPerThreadgroup:), ^id(IMP original) {
      return ^(id self, MTLSize grid, MTLSize threadsPerThreadgroup) {
        add(gCounters.dispatches);
        ((void (*)(id, SEL, MTLSize, MTLSize))original)(self, @selector(dispatchThreads:threadsPerThreadgroup:), grid,
                                                        threadsPerThreadgroup);
      };
    });
}

void hookDevice(Class deviceClass) {
    wrap(deviceClass, @selector(newBufferWithBytes:length:options:), ^id(IMP original) {
      return ^id(id self, const void* bytes, NSUInteger length, MTLResourceOptions options) {
        add(gCounters.bufferCreates);
        add(gCounters.bufferCreateBytes, length);
        return ((id (*)(id, SEL, const void*, NSUInteger, MTLResourceOptions))original)(
            self, @selector(newBufferWithBytes:length:options:), bytes, length, options);
      };
    });

    wrap(deviceClass, @selector(newBufferWithLength:options:), ^id(IMP original) {
      return ^id(id self, NSUInteger length, MTLResourceOptions options) {
        add(gCounters.bufferCreates);
        add(gCounters.bufferCreateBytes, length);
        return ((id (*)(id, SEL, NSUInteger, MTLResourceOptions))original)(
            self, @selector(newBufferWithLength:options:), length, options);
      };
    });

    wrap(deviceClass, @selector(newTextureWithDescriptor:), ^id(IMP original) {
      return ^id(id self, id descriptor) {
        add(gCounters.textureCreates);
        return ((id (*)(id, SEL, id))original)(self, @selector(newTextureWithDescriptor:), descriptor);
      };
    });
}

void hookOnce(Class targetClass, void (*hook)(Class)) {
    std::lock_guard<std::mutex> lock(gHookMutex);
    if (gHooked.insert(targetClass).second) hook(targetClass);
}

void hookCommandBuffer(Class commandBufferClass) {
    wrap(commandBufferClass, @selector(renderCommandEncoderWithDescriptor:), ^id(IMP original) {
      return ^id(id self, MTLRenderPassDescriptor* descriptor) {
        id encoder = ((id (*)(id, SEL, id))original)(self, @selector(renderCommandEncoderWithDescriptor:), descriptor);
        add(gCounters.renderPasses);
        if (encoder) {  // (a new encoder starts with no state: its address may be an old one's)
            gState = LastSetState{};
            gState.encoder = addressOf(encoder);
        }

        if (encoder) hookOnce(object_getClass(encoder), hookRenderEncoder);
        return encoder;
      };
    });

    auto computeStarted = [](id encoder) {
        add(gCounters.computePasses);
        if (encoder) hookOnce(object_getClass(encoder), hookComputeEncoder);
    };

    wrap(commandBufferClass, @selector(computeCommandEncoder), ^id(IMP original) {
      return ^id(id self) {
        id encoder = ((id (*)(id, SEL))original)(self, @selector(computeCommandEncoder));
        computeStarted(encoder);
        return encoder;
      };
    });

    wrap(commandBufferClass, @selector(computeCommandEncoderWithDescriptor:), ^id(IMP original) {
      return ^id(id self, id descriptor) {
        id encoder = ((id (*)(id, SEL, id))original)(self, @selector(computeCommandEncoderWithDescriptor:), descriptor);
        computeStarted(encoder);
        return encoder;
      };
    });

    wrap(commandBufferClass, @selector(blitCommandEncoder), ^id(IMP original) {
      return ^id(id self) {
        add(gCounters.blitPasses);
        return ((id (*)(id, SEL))original)(self, @selector(blitCommandEncoder));
      };
    });

    wrap(commandBufferClass, @selector(blitCommandEncoderWithDescriptor:), ^id(IMP original) {
      return ^id(id self, id descriptor) {
        add(gCounters.blitPasses);
        return ((id (*)(id, SEL, id))original)(self, @selector(blitCommandEncoderWithDescriptor:), descriptor);
      };
    });
}

}  // namespace

void Renderer::enableDrawCounters() {
    // The command buffer class the queue makes (never committed)
    id<MTLCommandBuffer> probe = [impl_->queue commandBuffer];
    hookOnce(object_getClass(probe), hookCommandBuffer);
    hookOnce(object_getClass(impl_->device), hookDevice);
}

void Renderer::resetGpuProfile() {
    if (impl_->profiler) impl_->profiler->reset();
}

Renderer::DrawCounters Renderer::drawCounters() const {
    DrawCounters counters;
    counters.renderPasses = gCounters.renderPasses;
    counters.computePasses = gCounters.computePasses;
    counters.blitPasses = gCounters.blitPasses;
    counters.draws = gCounters.draws;
    counters.triangles = gCounters.triangles;
    counters.dispatches = gCounters.dispatches;
    counters.pipelineStates = gCounters.pipelineStates;
    counters.depthStencilStates = gCounters.depthStencilStates;
    counters.textureBinds = gCounters.textureBinds;
    counters.bufferBinds = gCounters.bufferBinds;
    counters.bytesBinds = gCounters.bytesBinds;
    counters.samplerBinds = gCounters.samplerBinds;
    counters.bufferCreates = gCounters.bufferCreates;
    counters.bufferCreateBytes = gCounters.bufferCreateBytes;
    counters.textureCreates = gCounters.textureCreates;
    counters.pipelineRedundant = gCounters.pipelineRedundant;
    counters.depthStencilRedundant = gCounters.depthStencilRedundant;
    counters.textureRedundant = gCounters.textureRedundant;
    counters.bufferRedundant = gCounters.bufferRedundant;

    return counters;
}

void Renderer::resetDrawCounters() {
    for (std::atomic<u64>* counter :
         {&gCounters.renderPasses, &gCounters.computePasses, &gCounters.blitPasses, &gCounters.draws,
          &gCounters.triangles, &gCounters.dispatches, &gCounters.pipelineStates, &gCounters.depthStencilStates,
          &gCounters.textureBinds, &gCounters.bufferBinds, &gCounters.bytesBinds, &gCounters.samplerBinds,
          &gCounters.bufferCreates, &gCounters.bufferCreateBytes, &gCounters.textureCreates,
          &gCounters.pipelineRedundant, &gCounters.depthStencilRedundant, &gCounters.textureRedundant,
          &gCounters.bufferRedundant})
        *counter = 0;
}

// ---- the GPU resources ----------------------------------------------------------------------

Renderer::ResourceStats Renderer::resourceStats() const {
    const Impl& renderer = *impl_;
    ResourceStats stats;
    stats.deviceAllocatedBytes = u64(renderer.device.currentAllocatedSize);
    stats.deviceWorkingSetBytes = u64(renderer.device.recommendedMaxWorkingSetSize);

    auto addTexture = [&](id<MTLTexture> texture) {
        if (!texture) return;

        stats.textureCount++;
        stats.textureBytes += u64(texture.allocatedSize);
    };

    for (const auto& [key, texture] : renderer.textures) addTexture(texture);
    for (const auto& [key, texture] : renderer.rawTextures) addTexture(texture);
    for (const auto& [key, texture] : renderer.restoredDirts) addTexture(texture);

    auto addMesh = [&](const GpuMesh& mesh) {
        stats.meshCount++;
        for (id<MTLBuffer> buffer : {mesh.vertices, mesh.indices, mesh.blend})
            if (buffer) stats.meshBytes += u64(buffer.allocatedSize);
    };

    for (const auto& [key, mesh] : renderer.meshes) addMesh(mesh);
    for (const auto& [key, mesh] : renderer.skinnedMeshes) addMesh(mesh);
    stats.skinnedMeshCount = renderer.skinnedMeshes.size();
    stats.materialCount = renderer.materials.size();

    auto addTarget = [&](const char* name, id<MTLTexture> texture) {
        if (!texture) return;

        stats.targets.push_back({name, u64(texture.allocatedSize)});
        stats.targetBytes += u64(texture.allocatedSize);
    };

    addTarget("albedo", renderer.albedoRT);
    addTarget("normal", renderer.normalRT);
    addTarget("precomp", renderer.precompRT);
    addTarget("lightParams", renderer.lightParamsRT);
    addTarget("depth", renderer.depthRT);
    addTarget("stencil", renderer.stencilRT);
    addTarget("hdr", renderer.hdrRT);
    addTarget("copy", renderer.copyRT);
    addTarget("smog", renderer.smogRT);
    addTarget("shaft", renderer.shaftRT);
    addTarget("shaftTemp", renderer.shaftTempRT);
    addTarget("sceneDepth", renderer.sceneDepthRT);
    addTarget("scene", renderer.sceneRT);
    addTarget("aa", renderer.aaRT);
    addTarget("post", renderer.postRT);

    addTarget("half", renderer.halfRT);
    addTarget("dof", renderer.dofRT);
    addTarget("dofTemp", renderer.dofTempRT);
    addTarget("zoomBlur", renderer.zoomBlurRT);
    for (int i = 0; i < kBloomTargets; i++) addTarget(("bloom" + std::to_string(i)).c_str(), renderer.bloomRT[i]);
    addTarget("lens", renderer.lensRT);
    addTarget("perturbation", renderer.perturbationRT);
    addTarget("ao", renderer.aoRT);
    addTarget("aoPos", renderer.aoPosRT);
    addTarget("aoTemp", renderer.aoTempRT);
    addTarget("aoResult", renderer.aoResultRT);
    addTarget("viewport", renderer.viewportTarget);
    addTarget("gamma", renderer.gammaTarget);
    addTarget("tvViewCopy", renderer.tvViewCopy);
    addTarget("shadowMaps", renderer.shadowMaps);

    return stats;
}

}  // namespace Host::Render
