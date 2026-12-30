#include "VR/EyeOverlay.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#import <ImageIO/ImageIO.h>

#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"

namespace Host::VR {
namespace {

constexpr char kMeshFile[] = "/vr/quest2_controllers.mesh";  // tools/vr_controller_mesh.py
constexpr char kColourFile[] = "/vr/quest2_controllers.png";
constexpr char kMeshMagic[4] = {'Z', 'D', 'H', 'M'};
constexpr f32 kHandleTop = -0.025f;  // metres in the art's height: the handle is below the buttons' plate
constexpr f32 kLaserWidth = 0.003f;

constexpr char kShaders[] = R"(
#include <metal_stdlib>
using namespace metal;

struct Uniforms {
    float4x4 viewProjection;
    float4x4 place;
    float4 eye;
    float4 from;  // the laser's ends; the panel's half width and half height, and 1 for an opaque one, 2 for a scope
    float4 to;    // w: the ribbon's width
};
struct MeshVertex { packed_float3 position; packed_float3 normal; packed_float2 uv; };
struct Out { float4 position [[position, invariant]]; float2 uv; float3 normal; float3 toEye; };

vertex Out controllerVertex(uint id [[vertex_id]], const device MeshVertex* vertices [[buffer(0)]],
                            constant Uniforms& u [[buffer(1)]]) {
    const float4 world = u.place * float4(float3(vertices[id].position), 1);
    Out out;
    out.position = u.viewProjection * world;
    out.uv = vertices[id].uv;
    out.normal = (u.place * float4(float3(vertices[id].normal), 0)).xyz;
    out.toEye = u.eye.xyz - world.xyz;
    return out;
}
// Half transparent, with light of its own: it is seen in the dark, its outline the most
fragment float4 controllerFragment(Out in [[stage_in]], texture2d<float> colour [[texture(0)]]) {
    constexpr sampler linear(filter::linear, mip_filter::linear, address::repeat);
    const float facing = saturate(dot(normalize(in.normal), normalize(in.toEye)));
    const float3 base = colour.sample(linear, in.uv).rgb * (0.35 + 0.4 * facing);
    const float edge = pow(1 - facing, 2.5);
    const float alpha = 0.5 + 0.25 * edge;
    return float4((base + float3(0.25, 0.4, 0.45) * edge) * alpha, alpha);
}

vertex Out panelVertex(uint id [[vertex_id]], constant Uniforms& u [[buffer(1)]]) {
    const float2 corner = float2(id & 1, id >> 1);
    Out out;
    out.position = u.viewProjection * u.place * float4((corner.x * 2 - 1) * u.from.x, 0, (1 - corner.y * 2) * u.from.y, 1);
    out.uv = corner;
    out.normal = out.toEye = 0;
    return out;
}
fragment float4 panelFragment(Out in [[stage_in]], texture2d<float> image [[texture(0)]],
                              constant Uniforms& u [[buffer(1)]]) {
    constexpr sampler linear(filter::linear, mip_filter::linear, max_anisotropy(4));
    if (u.from.z == 0) return image.sample(linear, in.uv);
    // The scanner's screen is far smaller in the eye than its image: sixteen samples a pixel of a mipmap four times too large
    // keep its small print sharper than one of the right size
    const float2 x = dfdx(in.uv), y = dfdy(in.uv);
    float3 sum = 0;
    for (int i = 0; i < 16; ++i) {
        const float2 at = (float2(i & 3, i >> 2) - 1.5) * 0.25;
        sum += image.sample(linear, in.uv + x * at.x + y * at.y, gradient2d(x * 0.25, y * 0.25)).rgb;
    }
    // And sharpened by what is around it, as the stream and the lenses soften it
    const float3 here = sum / 16;
    const float3 around = image.sample(linear, in.uv, gradient2d(x * 2, y * 2)).rgb;
    const float3 sharp = saturate(here + (here - around) * 0.8);
    if (u.from.z == 1) return float4(sharp, 1);
    // The scope: a disc, through which the weapon's own glass still shines a little
    const float r = length(in.uv * 2 - 1);
    const float disc = 1 - smoothstep(1 - 2 * fwidth(r), 1.0, r);
    return float4(sharp * disc, 0.9 * disc);
}

vertex Out laserVertex(uint id [[vertex_id]], constant Uniforms& u [[buffer(1)]]) {
    const float along = id >> 1, side = float(id & 1) * 2 - 1;
    const float3 at = mix(u.from.xyz, u.to.xyz, along);
    const float3 across = normalize(cross(u.to.xyz - u.from.xyz, u.eye.xyz - at));
    Out out;
    out.position = u.viewProjection * float4(at + across * side * u.to.w * 0.5, 1);
    out.uv = float2(side, along);
    out.normal = out.toEye = 0;
    return out;
}
fragment float4 laserFragment(Out in [[stage_in]]) {
    const float alpha = 0.6 * (1 - 0.8 * in.uv.y) * (1 - 0.6 * abs(in.uv.x));
    return float4(float3(0.55, 0.9, 1.0) * alpha, alpha);
}
)";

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

id<MTLTexture> readImage(id<MTLDevice> device, id<MTLCommandQueue> queue, const std::string& path) {
    NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
    CGImageRef image = source ? CGImageSourceCreateImageAtIndex(source, 0, nullptr) : nullptr;
    if (source) CFRelease(source);
    if (!image) return nil;
    const size_t width = CGImageGetWidth(image), height = CGImageGetHeight(image);
    std::vector<u8> pixels(width * height * 4);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context =
        CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4, space, u32(kCGImageAlphaPremultipliedLast));
    CGContextDrawImage(context, CGRectMake(0, 0, CGFloat(width), CGFloat(height)), image);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
    CGImageRelease(image);

    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:YES];
    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    [texture replaceRegion:MTLRegionMake2D(0, 0, width, height)
               mipmapLevel:0
                 withBytes:pixels.data()
               bytesPerRow:width * 4];
    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    [blit generateMipmapsForTexture:texture];
    [blit endEncoding];
    [commandBuffer commit];
    return texture;
}

}  // namespace

struct EyeOverlay::Impl {
    id<MTLDevice> device;
    id<MTLRenderPipelineState> controllerDepth, controller, panel, laser;
    id<MTLDepthStencilState> writes, equal, tests, always;
    Mesh meshes[2];
    id<MTLTexture> colour;
    id<MTLTexture> ownDepth;

    bool build() {
        NSError* error = nil;
        id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:kShaders]
                                                      options:nil
                                                        error:&error];
        if (!library) {
            LOG_ERROR("vr: overlay shaders: %s", error.localizedDescription.UTF8String);
            return false;
        }

        const auto pipeline = [&](NSString* name, bool colourWritten) -> id<MTLRenderPipelineState> {
            MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
            descriptor.vertexFunction = [library newFunctionWithName:[name stringByAppendingString:@"Vertex"]];
            descriptor.fragmentFunction =
                colourWritten ? [library newFunctionWithName:[name stringByAppendingString:@"Fragment"]] : nil;
            descriptor.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            auto* attachment = descriptor.colorAttachments[0];
            attachment.pixelFormat = MTLPixelFormatBGRA8Unorm;
            attachment.writeMask = colourWritten ? MTLColorWriteMaskAll : MTLColorWriteMaskNone;
            attachment.blendingEnabled = YES;  // premultiplied
            attachment.sourceRGBBlendFactor = attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
            attachment.destinationRGBBlendFactor = attachment.destinationAlphaBlendFactor =
                MTLBlendFactorOneMinusSourceAlpha;
            NSError* failure = nil;
            id<MTLRenderPipelineState> made = [device newRenderPipelineStateWithDescriptor:descriptor error:&failure];
            if (!made) LOG_ERROR("vr: overlay %s: %s", name.UTF8String, failure.localizedDescription.UTF8String);
            return made;
        };
        const auto depthState = [&](MTLCompareFunction compare, bool write) {
            MTLDepthStencilDescriptor* descriptor = [MTLDepthStencilDescriptor new];
            descriptor.depthCompareFunction = compare;
            descriptor.depthWriteEnabled = write;
            return [device newDepthStencilStateWithDescriptor:descriptor];
        };
        controllerDepth = pipeline(@"controller", false);
        controller = pipeline(@"controller", true);
        panel = pipeline(@"panel", true);
        laser = pipeline(@"laser", true);
        writes = depthState(MTLCompareFunctionLess, true);
        equal = depthState(MTLCompareFunctionEqual, false);
        tests = depthState(MTLCompareFunctionLess, false);
        always = depthState(MTLCompareFunctionAlways, false);
        return controllerDepth && controller && panel && laser;
    }

    void readArt() {
        const std::string folder = Platform::resourcesDir();
        std::ifstream file(folder + kMeshFile, std::ios::binary);
        char magic[sizeof(kMeshMagic)] = {};
        if (!file.read(magic, sizeof(magic)) || std::memcmp(magic, kMeshMagic, sizeof(magic)) != 0 ||
            !readMesh(file, device, meshes[0]) || !readMesh(file, device, meshes[1])) {
            LOG_WARN("vr: no controllers to draw (%s%s)", folder.c_str(), kMeshFile);
            meshes[0].indexCount = meshes[1].indexCount = 0;
            return;
        }

        colour = readImage(device, [device newCommandQueue], folder + kColourFile);
        if (!colour) meshes[0].indexCount = meshes[1].indexCount = 0;
    }

    id<MTLTexture> clearedDepth(NSUInteger width, NSUInteger height) {
        if (!ownDepth || ownDepth.width != width || ownDepth.height != height) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];
            descriptor.usage = MTLTextureUsageRenderTarget;
            descriptor.storageMode = MTLStorageModePrivate;
            ownDepth = [device newTextureWithDescriptor:descriptor];
        }

        return ownDepth;
    }
};

EyeOverlay::EyeOverlay(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
EyeOverlay::~EyeOverlay() = default;

std::unique_ptr<EyeOverlay> EyeOverlay::create(id<MTLDevice> device) {
    auto impl = std::make_unique<Impl>();
    impl->device = device;
    if (!impl->build()) return nullptr;
    impl->readArt();
    return std::unique_ptr<EyeOverlay>(new EyeOverlay(std::move(impl)));
}

void EyeOverlay::draw(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> color, id<MTLTexture> depth,
                      const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame) {
    Impl& own = *impl_;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = color;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.depthAttachment.texture = depth ? depth : own.clearedDepth(color.width, color.height);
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

    if (frame.screen) {
        uniforms.place = frame.screenPlace;
        uniforms.from[0] = frame.screenWidth * 0.5f;
        uniforms.from[1] = frame.screenHeight * 0.5f;
        uniforms.from[2] = frame.screenRound ? 2 : 1;
        set();
        [encoder setRenderPipelineState:own.panel];
        [encoder setDepthStencilState:own.tests];
        [encoder setFragmentTexture:frame.screen atIndex:0];
        quad();
        uniforms.from[2] = 0;
    }

    if (frame.panel) {
        uniforms.place = frame.panelPlace;
        uniforms.from[0] = frame.panelWidth * 0.5f;
        uniforms.from[1] = frame.panelHeight * 0.5f;
        set();
        [encoder setRenderPipelineState:own.panel];
        [encoder setDepthStencilState:own.always];
        [encoder setFragmentTexture:frame.panel atIndex:0];
        quad();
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
