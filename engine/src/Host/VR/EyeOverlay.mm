#include "VR/EyeOverlay.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"
#include "Render/MetalForPlainCpp.h"

namespace Host::VR {
namespace {

constexpr char kMeshFile[] = "/vr/quest2_controllers.mesh";  // tools/vr_controller_mesh.py
constexpr char kColourFile[] = "/vr/quest2_controllers.png";
constexpr char kMeshMagic[4] = {'Z', 'D', 'H', 'M'};
constexpr f32 kHandleTop = -0.025f;  // metres in the art's height: the handle is below the buttons' plate
constexpr f32 kLaserWidth = 0.003f;
constexpr u32 kChannels = 4;
constexpr auto kAllChannels =
    MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue | MTLColorWriteMaskAlpha;
constexpr char kLibrary[] = "zd/vr/overlay";

struct Uniforms {
    Gear::Mat4 viewProjection;
    Gear::Mat4 place;
    f32 eye[4] = {};
    f32 from[4] = {};
    f32 to[4] = {};
};

struct Mesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> triangles;
    u32 indexCount = 0;
    Gear::Vec3 handle;  // the handle's middle, which the grip holds
};

// The art's axes (x to the left, y up, z ahead) as right, ahead, up
void toPlaceAxes(f32* v) {
    const f32 x = v[0], y = v[1], z = v[2];
    v[0] = -x;
    v[1] = z;
    v[2] = y;
}

bool readMesh(std::ifstream& file, id<MTLDevice> device, Mesh& mesh) {
    constexpr size_t kFloats = 8;  // position, normal, uv
    u32 counts[2] = {};
    if (!file.read(reinterpret_cast<char*>(counts), sizeof(counts)) || counts[0] > 1000000 || counts[1] > 3000000)
        return false;
    std::vector<f32> vertices(counts[0] * kFloats);
    std::vector<u32> triangles(counts[1]);
    if (!file.read(reinterpret_cast<char*>(vertices.data()), std::streamsize(vertices.size() * sizeof(f32))) ||
        !file.read(reinterpret_cast<char*>(triangles.data()), std::streamsize(triangles.size() * sizeof(u32))))
        return false;
    Gear::Vec3 low{1, 1, 1}, high{-1, -1, -1};
    for (size_t i = 0; i < vertices.size(); i += kFloats) {
        f32* v = &vertices[i];
        toPlaceAxes(v);
        toPlaceAxes(v + 3);
        if (v[2] > kHandleTop) continue;
        low = {std::fmin(low.x, v[0]), std::fmin(low.y, v[1]), std::fmin(low.z, v[2])};
        high = {std::fmax(high.x, v[0]), std::fmax(high.y, v[1]), std::fmax(high.z, v[2])};
    }

    mesh.handle = (low + high) * 0.5f;
    mesh.vertices = [device newBufferWithBytes:vertices.data()
                                        length:vertices.size() * sizeof(f32)
                                       options:MTLResourceStorageModeShared];
    mesh.triangles = [device newBufferWithBytes:triangles.data()
                                         length:triangles.size() * sizeof(u32)
                                        options:MTLResourceStorageModeShared];
    mesh.indexCount = counts[1];
    return true;
}

// The next smaller level, each pixel the mean of four
std::vector<u8> halved(const std::vector<u8>& pixels, u32 size) {
    const u32 half = size / 2;
    std::vector<u8> made(size_t(half) * half * kChannels);
    for (u32 y = 0; y < half; ++y)
        for (u32 x = 0; x < half; ++x)
            for (u32 c = 0; c < kChannels; ++c) {
                const auto at = [&](u32 px, u32 py) { return u32(pixels[(size_t(py) * size + px) * kChannels + c]); };
                const u32 sum =
                    at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
                made[(size_t(y) * half + x) * kChannels + c] = u8((sum + 2) / 4);
            }
    return made;
}

// A square picture whose side is a power of two, with its smaller levels
id<MTLTexture> readImage(id<MTLDevice> device, const std::string& path) {
    SDL_Surface* file = SDL_LoadPNG(path.c_str());
    SDL_Surface* rgba = file ? SDL_ConvertSurface(file, SDL_PIXELFORMAT_RGBA32) : nullptr;
    if (file) SDL_DestroySurface(file);
    if (!rgba) return nil;
    const u32 side = u32(rgba->w);
    const bool square = rgba->w == rgba->h && std::has_single_bit(side);
    std::vector<u8> pixels(square ? size_t(side) * side * kChannels : 0);
    for (u32 y = 0; y < side && square; ++y)
        std::memcpy(&pixels[size_t(y) * side * kChannels],
                    static_cast<const u8*>(rgba->pixels) + size_t(y) * rgba->pitch, size_t(side) * kChannels);
    SDL_DestroySurface(rgba);
    if (!square) return nil;

    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:side
                                                                                         height:side
                                                                                      mipmapped:NO];
    const u32 levels = u32(std::bit_width(side));
    descriptor.mipmapLevelCount = levels;
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    for (u32 level = 0; level < levels; ++level) {
        const u32 size = side >> level;
        if (level) pixels = halved(pixels, size * 2);
        [texture replaceRegion:MTLRegionMake2D(0, 0, size, size)
                   mipmapLevel:level
                     withBytes:pixels.data()
                   bytesPerRow:size_t(size) * kChannels];
    }

    return texture;
}

}  // namespace

struct EyeOverlay::Impl {
    id<MTLDevice> device;
    id<MTLRenderPipelineState> controllerDepth, controller, panel, laser;
    id<MTLDepthStencilState> writes, equal, tests, always;
    Mesh meshes[2];
    id<MTLTexture> colour;
    id<MTLTexture> depthRT;  // for an eye without a scene

    id<MTLSamplerState> clamped, repeated;

    id<MTLRenderPipelineState> pipeline(id<MTLLibrary> library, const std::string& name, bool colourWritten) {
        const std::string vertexName = "vs_" + name, fragmentName = "ps_" + name;
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [library newFunctionWithName:@(vertexName.c_str())];
        if (colourWritten) descriptor.fragmentFunction = [library newFunctionWithName:@(fragmentName.c_str())];
        descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        auto* blended = descriptor.colorAttachments[0];
        blended.pixelFormat = MTLPixelFormatBGRA8Unorm;
        blended.writeMask = colourWritten ? kAllChannels : MTLColorWriteMaskNone;
        blended.blendingEnabled = YES;  // premultiplied
        blended.sourceRGBBlendFactor = blended.sourceAlphaBlendFactor = MTLBlendFactorOne;
        blended.destinationRGBBlendFactor = blended.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        NSError* error = nil;
        id<MTLRenderPipelineState> made = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!made) LOG_ERROR("vr: overlay %s: %s", name.c_str(), error.localizedDescription.UTF8String);
        return made;
    }

    id<MTLDepthStencilState> depthState(MTLCompareFunction compare, bool write) {
        MTLDepthStencilDescriptor* depthDescriptor = [MTLDepthStencilDescriptor new];
        depthDescriptor.depthCompareFunction = compare;
        depthDescriptor.depthWriteEnabled = write;
        return [device newDepthStencilStateWithDescriptor:depthDescriptor];
    }

    id<MTLSamplerState> sampler(MTLSamplerAddressMode address, u32 anisotropy) {
        MTLSamplerDescriptor* descriptor = [MTLSamplerDescriptor new];
        descriptor.minFilter = descriptor.magFilter = MTLSamplerMinMagFilterLinear;
        descriptor.mipFilter = MTLSamplerMipFilterLinear;
        descriptor.sAddressMode = descriptor.tAddressMode = address;
        descriptor.maxAnisotropy = anisotropy;
        return [device newSamplerStateWithDescriptor:descriptor];
    }

    bool build() {
#ifdef ZD_USE_VULKAN
        id<MTLLibrary> library = device->library(kLibrary);
#else
        NSError* error = nil;
        const std::string path =
            (Platform::resourcesDir() / "shaders" / (std::string(kLibrary) + ".metallib")).string();
        id<MTLLibrary> library = [device newLibraryWithURL:[NSURL fileURLWithPath:@(path.c_str())] error:&error];
        if (!library) {
            LOG_ERROR("vr: overlay shaders: %s", error.localizedDescription.UTF8String);
            return false;
        }
#endif
        controllerDepth = pipeline(library, "Controller", false);
        controller = pipeline(library, "Controller", true);
        panel = pipeline(library, "Panel", true);
        laser = pipeline(library, "Laser", true);
        writes = depthState(MTLCompareFunctionLess, true);
        equal = depthState(MTLCompareFunctionEqual, false);
        tests = depthState(MTLCompareFunctionLess, false);
        always = depthState(MTLCompareFunctionAlways, false);
        clamped = sampler(MTLSamplerAddressModeClampToEdge, 4);
        repeated = sampler(MTLSamplerAddressModeRepeat, 1);
        return controllerDepth && controller && panel && laser;
    }

    void readArt() {
        const std::string folder = Platform::resourcesDir().string();
        std::ifstream file(folder + kMeshFile, std::ios::binary);
        char magic[sizeof(kMeshMagic)] = {};
        if (!file.read(magic, sizeof(magic)) || std::memcmp(magic, kMeshMagic, sizeof(magic)) != 0 ||
            !readMesh(file, device, meshes[0]) || !readMesh(file, device, meshes[1])) {
            LOG_WARN("vr: no controllers to draw (%s%s)", folder.c_str(), kMeshFile);
            meshes[0].indexCount = meshes[1].indexCount = 0;
            return;
        }

        colour = readImage(device, folder + kColourFile);
        if (!colour) meshes[0].indexCount = meshes[1].indexCount = 0;
    }

    id<MTLTexture> clearedDepth(u32 width, u32 height) {
        if (!depthRT || depthRT.width != width || depthRT.height != height) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];
            descriptor.usage = MTLTextureUsageRenderTarget;
            descriptor.storageMode = MTLStorageModePrivate;
            depthRT = [device newTextureWithDescriptor:descriptor];
        }

        return depthRT;
    }
};

EyeOverlay::EyeOverlay(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
EyeOverlay::~EyeOverlay() = default;

std::unique_ptr<EyeOverlay> EyeOverlay::create(Render::DeviceHandle device) {
    auto impl = std::make_unique<Impl>();
    impl->device = (__bridge id<MTLDevice>)device.native;
    if (!impl->build()) return nullptr;
    impl->readArt();
    return std::unique_ptr<EyeOverlay>(new EyeOverlay(std::move(impl)));
}

void EyeOverlay::draw(Render::CommandBufferHandle commands, Render::TextureHandle image, void* sceneDepth,
                      const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame) {
    Impl& own = *impl_;
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)commands.native;
    id<MTLTexture> color = (__bridge id<MTLTexture>)image.native;
    id<MTLTexture> depth = (__bridge id<MTLTexture>)sceneDepth;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = color;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = depth ? depth : own.clearedDepth(u32(color.width), u32(color.height));
    pass.depthAttachment.loadAction = depth ? MTLLoadActionLoad : MTLLoadActionClear;
    pass.depthAttachment.clearDepth = 1;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    encoder.label = @"vr: overlay";

    Uniforms uniforms;
    uniforms.viewProjection = viewProjection;
    std::memcpy(uniforms.eye, &eye, sizeof(eye));
    const auto set = [&] {
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
        [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
    };
    const auto quad = [&] { [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4]; };

    [encoder setFragmentSamplerState:own.clamped atIndex:0];
    if (frame.screen) {
        uniforms.place = frame.screenPlace;
        uniforms.from[0] = frame.screenWidth * 0.5f;
        uniforms.from[1] = frame.screenHeight * 0.5f;
        uniforms.from[2] = frame.screenRound ? 2 : 1;
        set();
        [encoder setRenderPipelineState:own.panel];
        [encoder setDepthStencilState:own.tests];
        [encoder setFragmentTexture:(__bridge id<MTLTexture>)frame.screen.native atIndex:0];
        quad();
        uniforms.from[2] = 0;
    }

    if (frame.panel) {
        uniforms.place = frame.panelPlace;
        uniforms.from[0] = frame.panelWidth * 0.5f;
        uniforms.from[1] = frame.panelHeight * 0.5f;
        std::memcpy(uniforms.to, frame.part, sizeof(frame.part));
        set();
        [encoder setRenderPipelineState:own.panel];
        [encoder setDepthStencilState:own.always];
        [encoder setFragmentTexture:(__bridge id<MTLTexture>)frame.panel.native atIndex:0];
        quad();
        if (frame.partShown) {
            uniforms.place = frame.partPlace;
            uniforms.from[0] = frame.partWidth * 0.5f;
            uniforms.from[1] = frame.partHeight * 0.5f;
            uniforms.from[2] = 3;
            set();
            quad();
            uniforms.from[2] = 0;
        }
    }

    // The depth first: only the nearest surface shows through itself
    for (int hand = 0; hand < 2; ++hand) {
        const Mesh& mesh = own.meshes[hand];
        if (!frame.controllers[hand].shown || !mesh.indexCount) continue;
        Gear::Mat4 toGrip;
        toGrip.m[12] = -mesh.handle.x;
        toGrip.m[13] = -mesh.handle.y;
        toGrip.m[14] = -mesh.handle.z;
        uniforms.place = frame.controllers[hand].place * toGrip;
        set();
        [encoder setVertexBuffer:mesh.vertices offset:0 atIndex:0];
        [encoder setFragmentTexture:own.colour atIndex:0];
        [encoder setFragmentSamplerState:own.repeated atIndex:0];
        for (const bool colourWritten : {false, true}) {
            [encoder setRenderPipelineState:colourWritten ? own.controller : own.controllerDepth];
            [encoder setDepthStencilState:colourWritten ? own.equal : own.writes];
            [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:mesh.indexCount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:mesh.triangles
                         indexBufferOffset:0];
        }
    }

    if (frame.laser) {
        std::memcpy(uniforms.from, &frame.laserFrom, sizeof(frame.laserFrom));
        std::memcpy(uniforms.to, &frame.laserTo, sizeof(frame.laserTo));
        uniforms.to[3] = kLaserWidth;
        set();
        [encoder setRenderPipelineState:own.laser];
        [encoder setDepthStencilState:own.tests];
        quad();
    }

    [encoder endEncoding];
}

}  // namespace Host::VR
