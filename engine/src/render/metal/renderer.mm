#include "render/renderer.h"

#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "core/log.h"

namespace render {

core::Vec3 Camera::forward() const {
    return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
}

core::Vec3 Camera::right() const { return core::normalize(core::cross(forward(), {0, 0, 1})); }

core::Mat4 Camera::view() const { return core::Mat4::lookAt(position, position + forward(), {0, 0, 1}); }

namespace {

struct FrameUniforms {
    f32 viewProj[16];
    f32 cameraPos[4];
    f32 sunDir[4];
    f32 params[4];
};

struct DrawUniforms {
    f32 model[16];
};

struct GpuMesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    std::vector<k3d::MeshPart> parts;
};

struct GpuMaterial {
    id<MTLTexture> diffuse;
    k3d::AlphaMode alpha = k3d::AlphaMode::Opaque;
};

struct DrawItem {
    const GpuMesh* mesh;
    const k3d::MeshPart* part;
    const GpuMaterial* material;
    core::Mat4 model;
    core::Vec3 center;  // for back-to-front sorting of blended draws
};

MTLPixelFormat metalFormat(k3d::PixelFormat f) {
    switch (f) {
        case k3d::PixelFormat::A8R8G8B8: return MTLPixelFormatBGRA8Unorm;
        case k3d::PixelFormat::DXT1: return MTLPixelFormatBC1_RGBA;
        case k3d::PixelFormat::DXT3: return MTLPixelFormatBC2_RGBA;
        case k3d::PixelFormat::DXT5: return MTLPixelFormatBC3_RGBA;
        case k3d::PixelFormat::BC4: return MTLPixelFormatBC4_RUnorm;
        case k3d::PixelFormat::BC5: return MTLPixelFormatBC5_RGUnorm;
        case k3d::PixelFormat::L8: return MTLPixelFormatR8Unorm;
        case k3d::PixelFormat::A8L8: return MTLPixelFormatRG8Unorm;
    }
    return MTLPixelFormatInvalid;
}

}  // namespace

struct Renderer::Impl {
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipelines[3];  // indexed by k3d::AlphaMode
    id<MTLDepthStencilState> depthWrite;
    id<MTLDepthStencilState> depthTestOnly;
    id<MTLSamplerState> sampler;
    id<MTLTexture> white;

    std::unordered_map<u32, GpuMesh> meshes;
    std::unordered_map<u32, id<MTLTexture>> textures;
    std::unordered_map<u32, GpuMaterial> materials;
    GpuMaterial fallbackMaterial;
    std::vector<DrawItem> opaque, mask, blend;

    Impl(id<MTLDevice> dev, const std::string& shaderPath) : device(dev) {
        queue = [device newCommandQueue];

        NSError* error = nil;
        NSString* source = [NSString stringWithContentsOfFile:@(shaderPath.c_str()) encoding:NSUTF8StringEncoding error:&error];
        if (!source) throw core::LoadError("can't read shaders: " + shaderPath);
        id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
        if (!library) throw core::LoadError(std::string("shader compile failed: ") + error.localizedDescription.UTF8String);

        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
        const NSUInteger offsets[4] = {0, 12, 24, 32};
        const MTLVertexFormat formats[4] = {MTLVertexFormatFloat3, MTLVertexFormatFloat3, MTLVertexFormatFloat2,
                                            MTLVertexFormatFloat2};
        for (int i = 0; i < 4; i++) {
            vd.attributes[i].format = formats[i];
            vd.attributes[i].offset = offsets[i];
            vd.attributes[i].bufferIndex = 0;
        }
        vd.layouts[0].stride = sizeof(k3d::Vertex);

        const char* fragments[3] = {"fs_opaque", "fs_mask", "fs_blend"};
        for (int i = 0; i < 3; i++) {
            MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
            pd.vertexFunction = [library newFunctionWithName:@"vs_main"];
            pd.fragmentFunction = [library newFunctionWithName:@(fragments[i])];
            pd.vertexDescriptor = vd;
            pd.colorAttachments[0].pixelFormat = MTLPixelFormat(kColorFormat);
            pd.depthAttachmentPixelFormat = MTLPixelFormat(kDepthFormat);
            if (i == int(k3d::AlphaMode::Blend)) {
                auto* c = pd.colorAttachments[0];
                c.blendingEnabled = YES;
                c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                c.sourceAlphaBlendFactor = MTLBlendFactorOne;
                c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
            }
            pipelines[i] = [device newRenderPipelineStateWithDescriptor:pd error:&error];
            if (!pipelines[i]) throw core::LoadError(std::string("pipeline failed: ") + error.localizedDescription.UTF8String);
        }

        MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        depthWrite = [device newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = NO;
        depthTestOnly = [device newDepthStencilStateWithDescriptor:dd];

        MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
        sd.minFilter = MTLSamplerMinMagFilterLinear;
        sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = MTLSamplerAddressModeRepeat;
        sd.tAddressMode = MTLSamplerAddressModeRepeat;
        sd.maxAnisotropy = 8;
        sampler = [device newSamplerStateWithDescriptor:sd];

        MTLTextureDescriptor* wd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:1 height:1 mipmapped:NO];
        white = [device newTextureWithDescriptor:wd];
        const u32 px = 0xFFFFFFFF;
        [white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&px bytesPerRow:4];
        fallbackMaterial.diffuse = white;
    }

    id<MTLTexture> uploadTexture(const k3d::TextureData& t) {
        const auto& base = t.levels[0];
        if (k3d::isBlockCompressed(t.format) && (base.width % 4 || base.height % 4)) return nil;
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalFormat(t.format)
                                                                                     width:base.width
                                                                                    height:base.height
                                                                                 mipmapped:NO];
        d.mipmapLevelCount = t.levels.size();
        d.usage = MTLTextureUsageShaderRead;
        if (t.format == k3d::PixelFormat::L8 || t.format == k3d::PixelFormat::BC4) {
            d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                      MTLTextureSwizzleOne);
        } else if (t.format == k3d::PixelFormat::A8L8) {
            d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                      MTLTextureSwizzleGreen);
        }
        id<MTLTexture> tex = [device newTextureWithDescriptor:d];
        for (size_t i = 0; i < t.levels.size(); i++) {
            const auto& l = t.levels[i];
            NSUInteger rowBytes = k3d::isBlockCompressed(t.format)
                                      ? NSUInteger(std::max(1u, (l.width + 3) / 4)) * k3d::blockBytes(t.format)
                                      : NSUInteger(l.width) * k3d::bytesPerPixel(t.format);
            [tex replaceRegion:MTLRegionMake2D(0, 0, l.width, l.height)
                   mipmapLevel:i
                     withBytes:l.pixels.data()
                   bytesPerRow:rowBytes];
        }
        return tex;
    }

    const GpuMaterial* gpuMaterial(u32 mtaKey, k3d::Assets& assets) {
        if (!mtaKey) return &fallbackMaterial;
        if (auto it = materials.find(mtaKey); it != materials.end()) return &it->second;
        GpuMaterial gm = fallbackMaterial;
        if (auto m = assets.material(mtaKey)) {
            gm.alpha = m->alpha();
            if (u32 texKey = m->diffuseKey()) {
                auto it = textures.find(texKey);
                if (it == textures.end()) {
                    id<MTLTexture> tex = nil;
                    if (auto data = assets.texture(texKey)) tex = uploadTexture(*data);
                    it = textures.emplace(texKey, tex).first;
                }
                if (it->second) gm.diffuse = it->second;
            }
        }
        return &materials.emplace(mtaKey, gm).first->second;
    }

    void setScene(const k3d::Scene& scene, k3d::Assets& assets) {
        opaque.clear();
        mask.clear();
        blend.clear();
        for (const k3d::DrawInstance& inst : scene.instances) {
            auto mesh = assets.mesh(inst.meshKey);
            if (!mesh || mesh->render.vertices.empty()) continue;
            auto [it, inserted] = meshes.try_emplace(inst.meshKey);
            GpuMesh& gm = it->second;
            if (inserted) {
                const auto& rm = mesh->render;
                gm.vertices = [device newBufferWithBytes:rm.vertices.data()
                                                  length:rm.vertices.size() * sizeof(k3d::Vertex)
                                                 options:MTLResourceStorageModeShared];
                gm.indices = [device newBufferWithBytes:rm.indices.data()
                                                 length:rm.indices.size() * sizeof(u32)
                                                options:MTLResourceStorageModeShared];
                gm.parts = rm.parts;
            }
            core::Vec3 localCenter = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
            core::Vec3 center = inst.transform.transformPoint(localCenter);
            for (size_t p = 0; p < gm.parts.size(); p++) {
                const GpuMaterial* mat = gpuMaterial(p < inst.partMaterials.size() ? inst.partMaterials[p] : 0, assets);
                DrawItem item{&gm, &gm.parts[p], mat, inst.transform, center};
                switch (mat->alpha) {
                    case k3d::AlphaMode::Opaque: opaque.push_back(item); break;
                    case k3d::AlphaMode::Mask: mask.push_back(item); break;
                    case k3d::AlphaMode::Blend: blend.push_back(item); break;
                }
            }
        }
        LOG_INFO("renderer: %zu meshes, %zu textures, %zu materials; draws: %zu opaque, %zu mask, %zu blend",
                 meshes.size(), textures.size(), materials.size(), opaque.size(), mask.size(), blend.size());
    }

    FrameStats encode(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* pass, const Camera& cam, u32 w, u32 h) {
        FrameStats stats;
        FrameUniforms fu{};
        core::Mat4 proj = core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), 0.05f, 3000.0f);
        core::Mat4 vp = proj * cam.view();
        std::copy(std::begin(vp.m), std::end(vp.m), fu.viewProj);
        fu.cameraPos[0] = cam.position.x;
        fu.cameraPos[1] = cam.position.y;
        fu.cameraPos[2] = cam.position.z;
        core::Vec3 sun = core::normalize({0.35f, 0.25f, 0.9f});
        fu.sunDir[0] = sun.x;
        fu.sunDir[1] = sun.y;
        fu.sunDir[2] = sun.z;
        fu.params[0] = 0.5f;  // alpha test threshold; the real one (f4_AlphaThreshold) isn't decoded yet

        std::sort(blend.begin(), blend.end(), [&](const DrawItem& a, const DrawItem& b) {
            return core::length(a.center - cam.position) > core::length(b.center - cam.position);
        });

        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentSamplerState:sampler atIndex:0];

        auto drawList = [&](const std::vector<DrawItem>& items, k3d::AlphaMode mode) {
            [enc setRenderPipelineState:pipelines[int(mode)]];
            [enc setDepthStencilState:mode == k3d::AlphaMode::Blend ? depthTestOnly : depthWrite];
            for (const DrawItem& d : items) {
                DrawUniforms du;
                std::copy(std::begin(d.model.m), std::end(d.model.m), du.model);
                [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
                [enc setVertexBytes:&du length:sizeof(du) atIndex:2];
                [enc setFragmentTexture:d.material->diffuse atIndex:0];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:d.part->indexCount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:d.mesh->indices
                         indexBufferOffset:d.part->firstIndex * sizeof(u32)];
                stats.drawCalls++;
            }
        };
        drawList(opaque, k3d::AlphaMode::Opaque);
        drawList(mask, k3d::AlphaMode::Mask);
        drawList(blend, k3d::AlphaMode::Blend);
        [enc endEncoding];
        return stats;
    }

    bool renderToPng(const Camera& cam, u32 w, u32 h, const std::string& path) {
        MTLTextureDescriptor* cd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kColorFormat)
                                                                                      width:w height:h mipmapped:NO];
        cd.usage = MTLTextureUsageRenderTarget;
        cd.storageMode = MTLStorageModePrivate;
        id<MTLTexture> color = [device newTextureWithDescriptor:cd];
        MTLTextureDescriptor* dd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormat(kDepthFormat)
                                                                                      width:w height:h mipmapped:NO];
        dd.usage = MTLTextureUsageRenderTarget;
        dd.storageMode = MTLStorageModePrivate;
        id<MTLTexture> depth = [device newTextureWithDescriptor:dd];

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = color;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0.10, 0.10, 0.10, 1);
        pass.depthAttachment.texture = depth;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionDontCare;
        pass.depthAttachment.clearDepth = 1.0;

        id<MTLCommandBuffer> cb = [queue commandBuffer];
        encode(cb, pass, cam, w, h);
        id<MTLBuffer> readback = [device newBufferWithLength:size_t(w) * h * 4 options:MTLResourceStorageModeShared];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
        [blit copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                   sourceSize:MTLSizeMake(w, h, 1) toBuffer:readback destinationOffset:0
          destinationBytesPerRow:w * 4 destinationBytesPerImage:size_t(w) * h * 4];
        [blit endEncoding];
        [cb commit];
        [cb waitUntilCompleted];

        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(readback.contents, w, h, 8, w * 4, cs,
                                                 CGBitmapInfo(kCGImageAlphaNoneSkipFirst) | CGBitmapInfo(kCGBitmapByteOrder32Little));
        CGImageRef img = CGBitmapContextCreateImage(ctx);
        NSURL* url = [NSURL fileURLWithPath:@(path.c_str())];
        CGImageDestinationRef dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, nullptr);
        bool ok = dest != nullptr;
        if (dest) {
            CGImageDestinationAddImage(dest, img, nullptr);
            ok = CGImageDestinationFinalize(dest);
            CFRelease(dest);
        }
        CGImageRelease(img);
        CGContextRelease(ctx);
        CGColorSpaceRelease(cs);
        return ok;
    }
};

Renderer::Renderer(void* device, const std::string& shaderPath)
    : impl_(std::make_unique<Impl>((__bridge id<MTLDevice>)device, shaderPath)) {}

Renderer::~Renderer() = default;

void Renderer::setScene(const k3d::Scene& scene, k3d::Assets& assets) { impl_->setScene(scene, assets); }

FrameStats Renderer::encode(void* commandBuffer, void* pass, const Camera& camera, u32 width, u32 height) {
    return impl_->encode((__bridge id<MTLCommandBuffer>)commandBuffer, (__bridge MTLRenderPassDescriptor*)pass, camera,
                         width, height);
}

bool Renderer::renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path) {
    return impl_->renderToPng(camera, width, height, path);
}

}  // namespace render
