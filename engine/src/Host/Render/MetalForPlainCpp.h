#pragma once

// MetalForPlainCpp: how a plain C++ file (not Objective-C++) reads the renderer's headers.
//
// Renderer::Impl (RendererImpl.h) is one struct whose members are the Metal objects of every pass (`id<MTLTexture>`
// and the like) and whose member functions are written in several files. The files that hold the backend-neutral
// half of those members (Render/Scene, Render/Lights, Render/Shadows, Render/Resources, Render/Particles,
// Render/ViewSettings: the draw lists, the light picking, the shadow levels, the material rules...) call no Metal
// function, so they are plain C++ (.cpp) and must be able to read Impl's declaration. This header gives them Metal's
// object types:
//
//   Objective-C++ (__OBJC__)  `<Metal/Metal.h>` itself: nothing changes for the Metal files.
//   plain C++                 `id<MTLTexture>` and its kin are `GpuRef<MTLTexture>`, one pointer that keeps the object
//                             alive the way ARC does (retain on copy, release on destruction, through
//                             gpuObjectRetain / gpuObjectRelease, defined in MetalObjects.mm), so a struct that holds
//                             Metal objects (DrawItem, GpuMaterial, ViewSettings...) has the same size, the same member
//                             offsets and the same ownership whichever file copies it.
//
// The layout is checked when the renderer starts (`checkImplLayout`, Device.mm), not assumed. A plain C++ file never
// sends a message to an object: it only moves the references around; a function that does is an Objective-C++ file's
// (the Metal half of its concern). The Vulkan plan (docs/after-finishing/vulkan-backend.md, step V3) replaces these
// members with the GPU layer's handles; this header is the stand-in until then and is deleted by it.
// Nothing in the original: a tool of the port.

#ifdef __OBJC__

#import <Metal/Metal.h>

#else

#include <cstddef>

// Metal's own spellings that a header names in a declaration (their protocols, as incomplete types, and the numbers)
struct MTLDevice;
struct MTLCommandQueue;
struct MTLCommandBuffer;
struct MTLRenderCommandEncoder;
struct MTLComputeCommandEncoder;
struct MTLBlitCommandEncoder;
struct MTLRenderPipelineState;
struct MTLComputePipelineState;
struct MTLDepthStencilState;
struct MTLSamplerState;
struct MTLTexture;
struct MTLBuffer;
struct MTLLibrary;
struct MTLFunction;
struct MTLCounterSet;
struct MTLCounterSampleBuffer;
struct MTLVertexDescriptor;
struct MTLRenderPassDescriptor;
struct MTLComputePassDescriptor;
struct MTLBlitPassDescriptor;

using NSUInteger = unsigned long;

#ifdef ZD_USE_VULKAN
#include "Render/Vulkan/Passes/Formats.h"
#else
enum MTLPixelFormat : NSUInteger { MTLPixelFormatInvalid = 0 };
enum MTLCullMode : NSUInteger { MTLCullModeNone = 0 };
#endif

struct MTLScissorRect {
    NSUInteger x, y, width, height;
};

void gpuObjectRetain(void* object);
void gpuObjectRelease(void* object);
long gpuObjectRetainCount(const void* object);
const void* gpuBufferContents(const void* buffer);  // MTLBuffer contents, of a shared buffer
size_t gpuBufferLength(const void* buffer);         // MTLBuffer length

// One Metal object, as a plain C++ file holds it: the pointer, with the reference count kept by copies and destructors.
// A plain C++ file never calls a function that returns or takes a bare `id` (the two kinds of file pass it in different
// registers: tools/check_neutral_render.py lists them); an object it needs from the Metal half comes as a borrowed
// pointer (`void*`, the Metal half keeps it alive) that `borrow` takes a reference to.
template <class Protocol>
class GpuRef {
public:
    GpuRef() = default;
    GpuRef(std::nullptr_t) {}

    static GpuRef borrow(void* object) {
        GpuRef ref;
        gpuObjectRetain(object);
        ref.object_ = object;
        return ref;
    }

    // An object the Metal half made for this caller, handed over with its one reference (`__bridge_retained`)
    static GpuRef adopt(void* object) {
        GpuRef ref;
        ref.object_ = object;
        return ref;
    }

#ifdef ZD_USE_VULKAN
    Protocol* operator->() const { return static_cast<Protocol*>(object_); }
    Protocol& operator*() const { return *static_cast<Protocol*>(object_); }
#endif
    void* raw() const { return object_; }
    long retainCount() const { return gpuObjectRetainCount(object_); }
    GpuRef(const GpuRef& other) : object_(other.object_) { gpuObjectRetain(object_); }
    GpuRef(GpuRef&& other) noexcept : object_(other.object_) { other.object_ = nullptr; }

    GpuRef& operator=(const GpuRef& other) {
        gpuObjectRetain(other.object_);
        gpuObjectRelease(object_);
        object_ = other.object_;
        return *this;
    }

    GpuRef& operator=(GpuRef&& other) noexcept {
        if (this != &other) {
            gpuObjectRelease(object_);
            object_ = other.object_;
            other.object_ = nullptr;
        }

        return *this;
    }

    ~GpuRef() { gpuObjectRelease(object_); }

    explicit operator bool() const { return object_ != nullptr; }
    bool operator==(std::nullptr_t) const { return object_ == nullptr; }
    bool operator!=(std::nullptr_t) const { return object_ != nullptr; }
    bool operator==(const GpuRef& other) const { return object_ == other.object_; }
    bool operator!=(const GpuRef& other) const { return object_ != other.object_; }

private:
    void* object_ = nullptr;
};

template <class Protocol>
using id = GpuRef<Protocol>;

inline constexpr std::nullptr_t nil = nullptr;

#endif  // __OBJC__
