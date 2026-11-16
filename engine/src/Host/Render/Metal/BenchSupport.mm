// What the benchmark runs need of the renderer (tools/perf_bench.py, docs/performance_report.md):
// offscreen frames paced like the window's, the draw counters, and the GPU resources' sizes.
// Nothing here is part of a frame of the game; a run that doesn't ask for it never reaches it.

#import <Metal/Metal.h>
#import <objc/runtime.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <set>

#include "Gear/Core/Perf.h"
#include "Render/Metal/renderer_impl.h"
#include "Render/Renderer.h"

namespace Host::Render {

// ---- the offscreen frames -------------------------------------------------------------------

namespace {
std::atomic<u64> gpuMs{0}, gpuFrames{0};  // the offscreen frames' GPU time so far (in microseconds)
}

f64 Renderer::submitOffscreenFrame(u32 width, u32 height,
                                   const std::function<void(void* commandBuffer, void* pass)>& encode) {
    Impl& r = *impl_;

    // The window's frame is an autorelease pool (Platform/Sdl/App.mm): what the encoding makes and drops
    // goes when the frame's encoding ends
    @autoreleasepool {
        const size_t slot = size_t(r.benchFrames % 3);
        f64 waitMs = 0;
        // The window's nextDrawable returns once one of its three drawables is free: the frame three
        // back must have completed
        if (id<MTLCommandBuffer> old = r.benchFlight[slot]) {
            const auto start = std::chrono::steady_clock::now();
            [old waitUntilCompleted];
            waitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            r.benchFlight[slot] = nil;
            if (Gear::perf::enabled()) Gear::perf::current[Gear::perf::kDrawableWait] += waitMs;
        }
        id<MTLTexture> target = r.benchTargets[slot];
        if (!target || target.width != width || target.height != height) {
            MTLTextureDescriptor* d =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];
            d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            d.storageMode = MTLStorageModePrivate;
            target = [r.device newTextureWithDescriptor:d];
            r.benchTargets[slot] = target;
        }
        // The pass the window gives the renderer (app.mm): the drawable, cleared to grey
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.10, 0.10, 1);
        id<MTLCommandBuffer> cb = [r.queue commandBuffer];
        {
            Gear::perf::Scope scope(Gear::perf::kRenderEncode);
            encode((__bridge void*)cb, (__bridge void*)pass);
        }
        // The frame's time on the GPU (start of its first pass to the end of its last, from the command buffer),
        // which needs no counters and so doesn't perturb the frame (ZD_PROFILE's per-pass table does)
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
          gpuMs.fetch_add(u64((done.GPUEndTime - done.GPUStartTime) * 1e6), std::memory_order_relaxed);
          gpuFrames.fetch_add(1, std::memory_order_relaxed);
        }];
        {
            Gear::perf::Scope scope(Gear::perf::kPresentCommit);
            [cb commit];
        }
        r.benchFlight[slot] = cb;
        r.benchFrames++;
        return waitMs;
    }
}

f64 Renderer::offscreenGpuMs() const {
    const u64 frames = gpuFrames.load();
    return frames ? f64(gpuMs.load()) / 1000.0 / f64(frames) : 0.0;
}

void Renderer::resetOffscreenGpu() {
    gpuMs = 0;
    gpuFrames = 0;
}

void Renderer::finishOffscreenFrames() {
    for (id<MTLCommandBuffer> cb : impl_->benchFlight)
        if (cb) [cb waitUntilCompleted];
}

// ---- the draw counters ----------------------------------------------------------------------

namespace {

struct Counters {
    std::atomic<u64> renderPasses{0}, computePasses{0}, blitPasses{0}, draws{0}, triangles{0}, dispatches{0};
    std::atomic<u64> pipelineStates{0}, depthStencilStates{0}, textureBinds{0}, bufferBinds{0}, bytesBinds{0},
        samplerBinds{0};
    std::atomic<u64> bufferCreates{0}, bufferCreateBytes{0}, textureCreates{0};

    // Calls that set what the encoder already had (the same pipeline, depth state, texture or buffer as the last set
    // on that encoder and slot): what a state cache would skip
    std::atomic<u64> pipelineRedundant{0}, depthStencilRedundant{0}, textureRedundant{0}, bufferRedundant{0};
} gCounters;

// What the encoder being written last set (the frame is encoded on one thread, one encoder at a time)
// (addresses, not references: the counters must not keep a texture alive)
struct EncoderState {
    const void* encoder = nullptr;
    const void* pipeline = nullptr;
    const void* depthStencil = nullptr;
    const void* vertexTexture[32] = {};
    const void* fragmentTexture[32] = {};
    const void* vertexBuffer[32] = {};
    const void* fragmentBuffer[32] = {};
    NSUInteger vertexOffset[32] = {}, fragmentOffset[32] = {};
};

thread_local EncoderState gState;

const void* addressOf(id object) { return (__bridge const void*)object; }

EncoderState& stateOf(id encoder) {
    if (gState.encoder != addressOf(encoder)) {
        gState = EncoderState{};
        gState.encoder = addressOf(encoder);
    }

    return gState;
}

std::mutex gHookMutex;
std::set<Class> gHooked;

void add(std::atomic<u64>& c, u64 n = 1) { c.fetch_add(n, std::memory_order_relaxed); }

u64 trianglesOf(MTLPrimitiveType type, NSUInteger count, NSUInteger instances) {
    if (type == MTLPrimitiveTypeTriangle) return u64(count / 3) * instances;
    if (type == MTLPrimitiveTypeTriangleStrip) return (count >= 2 ? u64(count - 2) : 0) * instances;
    return 0;
}

// Puts `block` in front of cls's selector, calling the method the class had.
void wrap(Class cls, SEL sel, id (^make)(IMP original)) {
    Method method = class_getInstanceMethod(cls, sel);
    if (!method) return;
    IMP original = method_getImplementation(method);
    IMP replacement = imp_implementationWithBlock(make(original));
    class_replaceMethod(cls, sel, replacement, method_getTypeEncoding(method));
}

void hookRenderEncoder(Class cls) {
    using P = MTLPrimitiveType;
    using IT = MTLIndexType;
    wrap(cls, @selector(drawPrimitives:vertexStart:vertexCount:), ^id(IMP o) {
      return ^(id self, P t, NSUInteger s, NSUInteger n) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(t, n, 1));
        ((void (*)(id, SEL, P, NSUInteger, NSUInteger))o)(self, @selector(drawPrimitives:vertexStart:vertexCount:), t,
                                                          s, n);
      };
    });

    wrap(cls, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:), ^id(IMP o) {
      return ^(id self, P t, NSUInteger s, NSUInteger n, NSUInteger i) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(t, n, i));
        ((void (*)(id, SEL, P, NSUInteger, NSUInteger, NSUInteger))o)(
            self, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:), t, s, n, i);
      };
    });

    wrap(cls, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:), ^id(IMP o) {
      return ^(id self, P t, NSUInteger s, NSUInteger n, NSUInteger i, NSUInteger b) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(t, n, i));
        ((void (*)(id, SEL, P, NSUInteger, NSUInteger, NSUInteger, NSUInteger))o)(
            self, @selector(drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:), t, s, n, i, b);
      };
    });

    wrap(cls, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:), ^id(IMP o) {
      return ^(id self, P t, NSUInteger n, IT it, id<MTLBuffer> b, NSUInteger off) {
        add(gCounters.draws);
        add(gCounters.triangles, trianglesOf(t, n, 1));
        ((void (*)(id, SEL, P, NSUInteger, IT, id, NSUInteger))o)(
            self, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:), t, n, it, b,
            off);
      };
    });

    wrap(cls, @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:),
         ^id(IMP o) {
           return ^(id self, P t, NSUInteger n, IT it, id<MTLBuffer> b, NSUInteger off, NSUInteger i) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(t, n, i));
             ((void (*)(id, SEL, P, NSUInteger, IT, id, NSUInteger, NSUInteger))o)(
                 self,
                 @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:), t,
                 n, it, b, off, i);
           };
         });

    wrap(cls,
         @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:
                   baseInstance:),
         ^id(IMP o) {
           return ^(id self, P t, NSUInteger n, IT it, id<MTLBuffer> b, NSUInteger off, NSUInteger i, NSInteger bv,
                    NSUInteger bi) {
             add(gCounters.draws);
             add(gCounters.triangles, trianglesOf(t, n, i));
             ((void (*)(id, SEL, P, NSUInteger, IT, id, NSUInteger, NSUInteger, NSInteger, NSUInteger))o)(
                 self,
                 @selector(drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:
                           baseVertex:baseInstance:),
                 t, n, it, b, off, i, bv, bi);
           };
         });
    wrap(cls, @selector(setRenderPipelineState:), ^id(IMP o) {
      return ^(id self, id state) {
        add(gCounters.pipelineStates);
        EncoderState& e = stateOf(self);
        if (e.pipeline == addressOf(state)) add(gCounters.pipelineRedundant);
        e.pipeline = addressOf(state);
        ((void (*)(id, SEL, id))o)(self, @selector(setRenderPipelineState:), state);
      };
    });

    wrap(cls, @selector(setDepthStencilState:), ^id(IMP o) {
      return ^(id self, id state) {
        add(gCounters.depthStencilStates);
        EncoderState& e = stateOf(self);
        if (e.depthStencil == addressOf(state)) add(gCounters.depthStencilRedundant);
        e.depthStencil = addressOf(state);
        ((void (*)(id, SEL, id))o)(self, @selector(setDepthStencilState:), state);
      };
    });

    for (int fragment = 0; fragment < 2; fragment++) {
        const SEL sel = fragment ? @selector(setFragmentTexture:atIndex:) : @selector(setVertexTexture:atIndex:);
        wrap(cls, sel, ^id(IMP o) {
          return ^(id self, id texture, NSUInteger index) {
            add(gCounters.textureBinds);
            if (index < 32) {
                EncoderState& e = stateOf(self);
                const void*& last = fragment ? e.fragmentTexture[index] : e.vertexTexture[index];
                if (last == addressOf(texture)) add(gCounters.textureRedundant);
                last = addressOf(texture);
            }

            ((void (*)(id, SEL, id, NSUInteger))o)(self, sel, texture, index);
          };
        });
    }

    for (int fragment = 0; fragment < 2; fragment++) {
        const SEL sel =
            fragment ? @selector(setFragmentBuffer:offset:atIndex:) : @selector(setVertexBuffer:offset:atIndex:);
        wrap(cls, sel, ^id(IMP o) {
          return ^(id self, id buffer, NSUInteger offset, NSUInteger index) {
            add(gCounters.bufferBinds);
            if (index < 32) {
                EncoderState& e = stateOf(self);
                const void*& last = fragment ? e.fragmentBuffer[index] : e.vertexBuffer[index];
                NSUInteger& lastOffset = fragment ? e.fragmentOffset[index] : e.vertexOffset[index];
                if (last == addressOf(buffer) && lastOffset == offset) add(gCounters.bufferRedundant);
                last = addressOf(buffer);
                lastOffset = offset;
            }

            ((void (*)(id, SEL, id, NSUInteger, NSUInteger))o)(self, sel, buffer, offset, index);
          };
        });
    }

    for (SEL sel : { @selector(setVertexBytes:length:atIndex:), @selector(setFragmentBytes:length:atIndex:) }) {
        wrap(cls, sel, ^id(IMP o) {
          return ^(id self, const void* bytes, NSUInteger length, NSUInteger index) {
            add(gCounters.bytesBinds);
            ((void (*)(id, SEL, const void*, NSUInteger, NSUInteger))o)(self, sel, bytes, length, index);
          };
        });
    }

    for (SEL sel : { @selector(setVertexSamplerState:atIndex:), @selector(setFragmentSamplerState:atIndex:) }) {
        wrap(cls, sel, ^id(IMP o) {
          return ^(id self, id sampler, NSUInteger index) {
            add(gCounters.samplerBinds);
            ((void (*)(id, SEL, id, NSUInteger))o)(self, sel, sampler, index);
          };
        });
    }
}

void hookComputeEncoder(Class cls) {
    wrap(cls, @selector(dispatchThreadgroups:threadsPerThreadgroup:), ^id(IMP o) {
      return ^(id self, MTLSize groups, MTLSize threads) {
        add(gCounters.dispatches);
        ((void (*)(id, SEL, MTLSize, MTLSize))o)(self, @selector(dispatchThreadgroups:threadsPerThreadgroup:), groups,
                                                 threads);
      };
    });

    wrap(cls, @selector(dispatchThreads:threadsPerThreadgroup:), ^id(IMP o) {
      return ^(id self, MTLSize grid, MTLSize threads) {
        add(gCounters.dispatches);
        ((void (*)(id, SEL, MTLSize, MTLSize))o)(self, @selector(dispatchThreads:threadsPerThreadgroup:), grid,
                                                 threads);
      };
    });
}

void hookDevice(Class cls) {
    wrap(cls, @selector(newBufferWithBytes:length:options:), ^id(IMP o) {
      return ^id(id self, const void* bytes, NSUInteger length, MTLResourceOptions options) {
        add(gCounters.bufferCreates);
        add(gCounters.bufferCreateBytes, length);
        return ((id (*)(id, SEL, const void*, NSUInteger, MTLResourceOptions))o)(
            self, @selector(newBufferWithBytes:length:options:), bytes, length, options);
      };
    });

    wrap(cls, @selector(newBufferWithLength:options:), ^id(IMP o) {
      return ^id(id self, NSUInteger length, MTLResourceOptions options) {
        add(gCounters.bufferCreates);
        add(gCounters.bufferCreateBytes, length);
        return ((id (*)(id, SEL, NSUInteger, MTLResourceOptions))o)(self, @selector(newBufferWithLength:options:),
                                                                    length, options);
      };
    });

    wrap(cls, @selector(newTextureWithDescriptor:), ^id(IMP o) {
      return ^id(id self, id descriptor) {
        add(gCounters.textureCreates);
        return ((id (*)(id, SEL, id))o)(self, @selector(newTextureWithDescriptor:), descriptor);
      };
    });
}

void hookOnce(Class cls, void (*hook)(Class)) {
    std::lock_guard<std::mutex> lock(gHookMutex);
    if (gHooked.insert(cls).second) hook(cls);
}

void hookCommandBuffer(Class cls) {
    wrap(cls, @selector(renderCommandEncoderWithDescriptor:), ^id(IMP o) {
      return ^id(id self, MTLRenderPassDescriptor* d) {
        id encoder = ((id (*)(id, SEL, id))o)(self, @selector(renderCommandEncoderWithDescriptor:), d);
        add(gCounters.renderPasses);
        if (encoder) {  // (a new encoder starts with no state: its address may be an old one's)
            gState = EncoderState{};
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

    wrap(cls, @selector(computeCommandEncoder), ^id(IMP o) {
      return ^id(id self) {
        id encoder = ((id (*)(id, SEL))o)(self, @selector(computeCommandEncoder));
        computeStarted(encoder);
        return encoder;
      };
    });

    wrap(cls, @selector(computeCommandEncoderWithDescriptor:), ^id(IMP o) {
      return ^id(id self, id d) {
        id encoder = ((id (*)(id, SEL, id))o)(self, @selector(computeCommandEncoderWithDescriptor:), d);
        computeStarted(encoder);
        return encoder;
      };
    });

    wrap(cls, @selector(blitCommandEncoder), ^id(IMP o) {
      return ^id(id self) {
        add(gCounters.blitPasses);
        return ((id (*)(id, SEL))o)(self, @selector(blitCommandEncoder));
      };
    });

    wrap(cls, @selector(blitCommandEncoderWithDescriptor:), ^id(IMP o) {
      return ^id(id self, id d) {
        add(gCounters.blitPasses);
        return ((id (*)(id, SEL, id))o)(self, @selector(blitCommandEncoderWithDescriptor:), d);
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
    DrawCounters c;
    c.renderPasses = gCounters.renderPasses;
    c.computePasses = gCounters.computePasses;
    c.blitPasses = gCounters.blitPasses;
    c.draws = gCounters.draws;
    c.triangles = gCounters.triangles;
    c.dispatches = gCounters.dispatches;
    c.pipelineStates = gCounters.pipelineStates;
    c.depthStencilStates = gCounters.depthStencilStates;
    c.textureBinds = gCounters.textureBinds;
    c.bufferBinds = gCounters.bufferBinds;
    c.bytesBinds = gCounters.bytesBinds;
    c.samplerBinds = gCounters.samplerBinds;
    c.bufferCreates = gCounters.bufferCreates;
    c.bufferCreateBytes = gCounters.bufferCreateBytes;
    c.textureCreates = gCounters.textureCreates;
    c.pipelineRedundant = gCounters.pipelineRedundant;
    c.depthStencilRedundant = gCounters.depthStencilRedundant;
    c.textureRedundant = gCounters.textureRedundant;
    c.bufferRedundant = gCounters.bufferRedundant;

    return c;
}

void Renderer::resetDrawCounters() {
    for (std::atomic<u64>* c :
         {&gCounters.renderPasses, &gCounters.computePasses, &gCounters.blitPasses, &gCounters.draws,
          &gCounters.triangles, &gCounters.dispatches, &gCounters.pipelineStates, &gCounters.depthStencilStates,
          &gCounters.textureBinds, &gCounters.bufferBinds, &gCounters.bytesBinds, &gCounters.samplerBinds,
          &gCounters.bufferCreates, &gCounters.bufferCreateBytes, &gCounters.textureCreates,
          &gCounters.pipelineRedundant, &gCounters.depthStencilRedundant, &gCounters.textureRedundant,
          &gCounters.bufferRedundant})
        *c = 0;
}

// ---- the GPU resources ----------------------------------------------------------------------

Renderer::ResourceStats Renderer::resourceStats() const {
    const Impl& r = *impl_;
    ResourceStats s;
    s.deviceAllocatedBytes = u64(r.device.currentAllocatedSize);
    s.deviceWorkingSetBytes = u64(r.device.recommendedMaxWorkingSetSize);
    auto texture = [&](id<MTLTexture> t) {
        if (!t) return;
        s.textureCount++;
        s.textureBytes += u64(t.allocatedSize);
    };

    for (const auto& [key, t] : r.textures) texture(t);
    for (const auto& [key, t] : r.rawTextures) texture(t);
    for (const auto& [key, t] : r.restoredDirts) texture(t);
    auto mesh = [&](const GpuMesh& m) {
        s.meshCount++;
        for (id<MTLBuffer> b : {m.vertices, m.indices, m.blend})
            if (b) s.meshBytes += u64(b.allocatedSize);
    };

    for (const auto& [key, m] : r.meshes) mesh(m);
    for (const auto& [key, m] : r.skinnedMeshes) mesh(m);
    s.skinnedMeshCount = r.skinnedMeshes.size();
    s.materialCount = r.materials.size();
    auto target = [&](const char* name, id<MTLTexture> t) {
        if (!t) return;
        s.targets.push_back({name, u64(t.allocatedSize)});
        s.targetBytes += u64(t.allocatedSize);
    };

    target("albedo", r.albedoRT);
    target("normal", r.normalRT);
    target("precomp", r.precompRT);
    target("lightParams", r.lightParamsRT);
    target("depth", r.depthRT);
    target("stencil", r.stencilRT);
    target("hdr", r.hdrRT);
    target("copy", r.copyRT);
    target("smog", r.smogRT);
    target("shaft", r.shaftRT);
    target("shaftTemp", r.shaftTempRT);
    target("sceneDepth", r.sceneDepthRT);
    target("scene", r.sceneRT);
    target("aa", r.aaRT);
    target("post", r.postRT);

    target("half", r.halfRT);
    target("dof", r.dofRT);
    target("dofTemp", r.dofTempRT);
    target("zoomBlur", r.zoomBlurRT);
    for (int i = 0; i < 3; i++) target(("bloom" + std::to_string(i)).c_str(), r.bloomRT[i]);
    target("lens", r.lensRT);
    target("perturbation", r.perturbationRT);
    target("ao", r.aoRT);
    target("aoPos", r.aoPosRT);
    target("aoTemp", r.aoTempRT);
    target("aoResult", r.aoResultRT);
    target("viewport", r.viewportTarget);
    target("gamma", r.gammaTarget);
    target("tvViewCopy", r.tvViewCopy);
    target("shadowMaps", r.shadowMaps);

    return s;
}

}  // namespace Host::Render
