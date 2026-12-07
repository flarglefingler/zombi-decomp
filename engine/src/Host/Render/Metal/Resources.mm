// The renderer's GPU resources, the Metal half: what the scene's textures and meshes become on the Metal device (the
// uploads, the pixel formats, the sampler states of a texture's address modes) and the cached objects handed to the plain
// C++ half. Which layers draw, the GPU form of a material layer and the sweep are Render/Resources/Resources.cpp.
// Specified by docs/formats/material.md, lighting.md (Gamma) and docs/performance_report.md.

#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// Texture description flags (the .tex's flags, TextureDesc::flags) that make the exe sample a texture as sRGB (0x54E170
// gives GPU flag 0x10000000 for the first and 0x20000000 for the second, see Renderer::Impl::texture).
constexpr u32 kTexFlagLightmap = 0x2;  // lightmaps and RNM maps
constexpr u32 kTexFlagColourMap = 0x100000;  // colour maps

// Block-compressed textures are made of blocks of 4 x 4 pixels.
constexpr u32 kBlockPixels = 4;

// The address modes a .tex stores (+0x4E, +0x4F; 0x54D970 maps them): 0 clamp, 1 wrap, 2 mirror, 3 mirror once,
// 4 border.
constexpr u8 kAddressClamp = 0;
constexpr u8 kAddressWrap = 1;
constexpr u8 kAddressMirror = 2;
constexpr u8 kAddressMirrorOnce = 3;
constexpr u8 kAddressBorder = 4;

constexpr u32 kAddressKeyShift = 8;  // the sampler cache key is (filter << 16 | addressU << 8 | addressV)
constexpr u32 kFilterKeyShift = 16;

// The filter codes of 0x54D970 (the key's first byte; D3D9's MAG, MIN, MIP filters through 0x5BDA90)
constexpr u8 kFilterPoint = 1;  // point, point, point
constexpr u8 kFilterLinearNearestMip = 4;  // linear, linear, point
constexpr u8 kFilterAnisotropic = 5;  // linear, anisotropic, point
constexpr u8 kFilterTrilinear = 6;  // linear, linear, linear
constexpr u8 kFilterTrilinearAnisotropic = 7;  // linear, anisotropic, linear
constexpr NSUInteger kTextureAnisotropy = 9;  // K3D_core_AnisotropopyLevel (default.cfg)

// 0x54D970's code from the .tex's filter bits (+0xC), for a file texture (+0x4A of the texture is not 1)
u8 samplerFilterCode(u8 filterBits) {
    if (!(filterBits & 1)) return kFilterPoint;
    if (filterBits & 2) return (filterBits & 4) ? kFilterTrilinearAnisotropic : kFilterTrilinear;
    return (filterBits & 4) ? kFilterAnisotropic : kFilterLinearNearestMip;
}

MTLPixelFormat metalFormat(LyN::K3D::PixelFormat format) {
    switch (format) {
        case LyN::K3D::PixelFormat::A8R8G8B8:
            return MTLPixelFormatBGRA8Unorm;
        case LyN::K3D::PixelFormat::DXT1:
            return MTLPixelFormatBC1_RGBA;
        case LyN::K3D::PixelFormat::DXT3:
            return MTLPixelFormatBC2_RGBA;
        case LyN::K3D::PixelFormat::DXT5:
            return MTLPixelFormatBC3_RGBA;
        case LyN::K3D::PixelFormat::BC4:
            return MTLPixelFormatBC4_RUnorm;
        case LyN::K3D::PixelFormat::BC5:
            return MTLPixelFormatBC5_RGUnorm;
        case LyN::K3D::PixelFormat::L8:
            return MTLPixelFormatR8Unorm;
        case LyN::K3D::PixelFormat::A8L8:
            return MTLPixelFormatRG8Unorm;
    }

    return MTLPixelFormatInvalid;
}

// The sRGB variant for textures the engine samples with D3DSAMP_SRGBTEXTURE (0x5A9630).
MTLPixelFormat srgbFormat(MTLPixelFormat format) {
    switch (format) {
        case MTLPixelFormatBGRA8Unorm:
            return MTLPixelFormatBGRA8Unorm_sRGB;
        case MTLPixelFormatBC1_RGBA:
            return MTLPixelFormatBC1_RGBA_sRGB;
        case MTLPixelFormatBC2_RGBA:
            return MTLPixelFormatBC2_RGBA_sRGB;
        case MTLPixelFormatBC3_RGBA:
            return MTLPixelFormatBC3_RGBA_sRGB;
        case MTLPixelFormatR8Unorm:
            return MTLPixelFormatR8Unorm_sRGB;
        case MTLPixelFormatRG8Unorm:
            return MTLPixelFormatRG8Unorm_sRGB;
        default:
            return format;  // BC4 / BC5 have no sRGB form
    }
}

}  // namespace

// Uploads: textures, meshes and materials (the layers' GPU forms: BasicRabbids, SplashRabbids,
// K3D_material_Refraction, SkyMat, CrackDirt).
id<MTLTexture> Renderer::Impl::uploadTexture(const LyN::K3D::TextureData& textureData, bool srgb) {
    const auto& base = textureData.levels[0];
    if (LyN::K3D::isBlockCompressed(textureData.format) && (base.width % kBlockPixels || base.height % kBlockPixels))
        return nil;

    const MTLPixelFormat format = srgb ? srgbFormat(metalFormat(textureData.format)) : metalFormat(textureData.format);
    MTLTextureDescriptor* descriptor = textureData.faces == 6
                                           ? [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:format
                                                                                                   size:base.width
                                                                                              mipmapped:NO]
                                           : [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                                width:base.width
                                                                                               height:base.height
                                                                                            mipmapped:NO];

    descriptor.mipmapLevelCount = textureData.mips;
    descriptor.usage = MTLTextureUsageShaderRead;
    if (textureData.format == LyN::K3D::PixelFormat::L8 || textureData.format == LyN::K3D::PixelFormat::BC4) {
        descriptor.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                           MTLTextureSwizzleRed, MTLTextureSwizzleOne);
    } else if (textureData.format == LyN::K3D::PixelFormat::A8L8) {
        descriptor.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                           MTLTextureSwizzleRed, MTLTextureSwizzleGreen);
    }

    id<MTLTexture> gpuTexture = [device newTextureWithDescriptor:descriptor];
    for (size_t i = 0; i < textureData.levels.size(); i++) {
        const auto& level = textureData.levels[i];
        NSUInteger rowBytes = LyN::K3D::isBlockCompressed(textureData.format)
                                  ? NSUInteger(std::max(1u, (level.width + (kBlockPixels - 1)) / kBlockPixels)) *
                                        LyN::K3D::blockBytes(textureData.format)
                                  : NSUInteger(level.width) * LyN::K3D::bytesPerPixel(textureData.format);

        [gpuTexture replaceRegion:MTLRegionMake2D(0, 0, level.width, level.height)
                      mipmapLevel:i % textureData.mips
                            slice:i / textureData.mips
                        withBytes:level.pixels.data()
                      bytesPerRow:rowBytes
                    bytesPerImage:0];
    }

    return gpuTexture;
}

id<MTLTexture> Renderer::Impl::texture(u32 texKey, LyN::K3D::Assets& assets) {
    auto it = textures.find(texKey);
    if (it == textures.end()) {
        id<MTLTexture> gpuTexture = nil;

        // D3DSAMP_SRGBTEXTURE comes from the GPU texture's flags & ((device+0x256C & 0x80 | 0x40) << 22)
        // (0x5A9630). 0x54E170 gives .tex flag 0x2 (lightmaps and RNM maps only) GPU flag 0x10000000
        // and .tex flag 0x100000 (colour maps) 0x20000000. Device flag 0x80 (the gamma-correct
        // pipeline) is never set on PC, so only lightmaps are decoded; colour maps are sampled as
        // stored (see lighting.md, Gamma).
        if (auto asset = assets.texture(texKey)) {
            if (asset->desc.videoKey) {
                VideoTexture video;
                video.player = std::make_unique<LyN::Bink::Player>(assets.library(), asset->desc.videoKey);
                if (const LyN::Bink::Frame* frame = video.player->frame()) {
                    MTLTextureDescriptor* descriptor =
                        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                           width:frame->width
                                                                          height:frame->height
                                                                       mipmapped:NO];

                    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                    video.rgb = [device newTextureWithDescriptor:descriptor];
                    uploadVideoPlanes(video, frame);
                    video.dirty = true;
                    gpuTexture = video.rgb;
                    videoTextures.emplace(texKey, std::move(video));
                }
            } else if (!asset->data.levels.empty()) {
                const bool srgb = (asset->desc.flags & kTexFlagLightmap) ||
                                  (srgbAllGammaTextures && (asset->desc.flags & kTexFlagColourMap));

                // The pixels go to the GPU and the CPU's copy is let go: nothing reads them again but another
                // upload of this texture (rawTexture), which reads the file again (Assets::texturePixels)
                if (auto fullPixels = assets.texturePixels(texKey)) gpuTexture = uploadTexture(fullPixels->data, srgb);
                assets.releaseTexturePixels(texKey);
            }
        }

        it = textures.emplace(texKey, gpuTexture).first;
    }

    return it->second;
}

// texture() as the borrowed pointer the plain C++ files wrap (MetalForPlainCpp.h): the cache holds the texture
void* Renderer::Impl::textureBorrowed(u32 texKey, LyN::K3D::Assets& assets) {
    return (__bridge void*)texture(texKey, assets);
}

// The sampler state of a texture's own state: 0x54D430 builds it at load from the .tex's address bytes (+0x4E U,
// +0x4F V: 0 clamp, 1 wrap, 2 mirror, 3 mirror once, 4 border) and its filter bits (+0xC) through 0x54D970, and
// 0x5BDA90 / 0x5A2320 hand its code to Direct3D 9 as the mag, min and mip filters. The code (0x54D970): bit 0 clear
// is 1 (all point); bit 0 alone is 4 (linear, the nearest mip: the `(+0x4A != 1) + 3` of a file texture, whose +0x4A
// nothing sets [I]; the other code 3, no mips, is a render target's); bit 2 with it 5 (the min filter anisotropic,
// the nearest mip); bit 1 with it 6 (linear, trilinear), bits 1 and 2 7 (anisotropic and trilinear). The engine's
// default sampler (Device.mm) is code 4 on wrap, the 25,053 of 25,482 textures that say so; this returns nil for
// that and for cube maps (read by direction; the exe forces their address modes to clamp), and a state of its own for
// the other textures (429 with another filter, 7 with another address mode). The LOD bias is K3D_TextureLodBias
// (0x600630: no such key in default.cfg, the global stays 0), the anisotropy K3D_core_AnisotropopyLevel (9).
// Border (4) takes transparent black [I]: no shipped texture has it.
id<MTLSamplerState> Renderer::Impl::textureSampler(u32 texKey, LyN::K3D::Assets& assets) {
    if (!texKey) return nil;

    auto asset = assets.texture(texKey);
    if (!asset || asset->data.faces == 6) return nil;

    const u8 addressU = asset->desc.addressU;
    const u8 addressV = asset->desc.addressV;
    const u8 filter = samplerFilterCode(asset->desc.filterBits);
    if (addressU == kAddressWrap && addressV == kAddressWrap && filter == kFilterLinearNearestMip) return nil;

    const u32 key = u32(filter) << kFilterKeyShift | u32(addressU) << kAddressKeyShift | addressV;
    auto it = addressSamplers.find(key);

    if (it == addressSamplers.end()) {
        auto addressModeOf = [](u8 mode) {
            switch (mode) {
                case kAddressClamp:
                    return MTLSamplerAddressModeClampToEdge;
                case kAddressMirror:
                    return MTLSamplerAddressModeMirrorRepeat;
                case kAddressMirrorOnce:
                    return MTLSamplerAddressModeMirrorClampToEdge;
                case kAddressBorder:
                    return MTLSamplerAddressModeClampToBorderColor;
                default:
                    return MTLSamplerAddressModeRepeat;
            }
        };

        MTLSamplerDescriptor* descriptor = [MTLSamplerDescriptor new];
        const bool point = filter == kFilterPoint;
        descriptor.minFilter = point ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        descriptor.magFilter = point ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        descriptor.mipFilter = (filter == kFilterTrilinear || filter == kFilterTrilinearAnisotropic)
                                   ? MTLSamplerMipFilterLinear
                                   : MTLSamplerMipFilterNearest;
        descriptor.sAddressMode = addressModeOf(addressU);
        descriptor.tAddressMode = addressModeOf(addressV);
        descriptor.borderColor = MTLSamplerBorderColorTransparentBlack;
        descriptor.maxAnisotropy =
            (filter == kFilterAnisotropic || filter == kFilterTrilinearAnisotropic) ? kTextureAnisotropy : 1;
        it = addressSamplers.emplace(key, [device newSamplerStateWithDescriptor:descriptor]).first;
    }

    return it->second;
}

// textureSampler() as the borrowed pointer the plain C++ files wrap (MetalForPlainCpp.h): the cache holds the state
void* Renderer::Impl::textureSamplerBorrowed(u32 texKey, LyN::K3D::Assets& assets) {
    return (__bridge void*)textureSampler(texKey, assets);
}

id<MTLTexture> Renderer::Impl::rawTexture(u32 texKey, LyN::K3D::Assets& assets) {
    auto it = rawTextures.find(texKey);
    if (it == rawTextures.end()) {
        id<MTLTexture> gpuTexture = nil;
        if (assets.texture(texKey)) {
            if (auto fullPixels = assets.texturePixels(texKey)) gpuTexture = uploadTexture(fullPixels->data, false);
            assets.releaseTexturePixels(texKey);
        }

        it = rawTextures.emplace(texKey, gpuTexture).first;
    }

    return it->second;
}

const GpuMesh& Renderer::Impl::uploadMesh(u32 key, const LyN::K3D::Assets::Mesh& mesh) {
    auto [it, inserted] = meshes.try_emplace(key);
    GpuMesh& gpuMesh = it->second;
    if (inserted) {
        const auto& renderMesh = mesh.render;
        gpuMesh.vertices = [device newBufferWithBytes:renderMesh.vertices.data()
                                               length:renderMesh.vertices.size() * sizeof(LyN::K3D::Vertex)
                                              options:MTLResourceStorageModeShared];
        gpuMesh.indices = [device newBufferWithBytes:renderMesh.indices.data()
                                              length:renderMesh.indices.size() * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
        gpuMesh.parts = renderMesh.parts;
    }

    return gpuMesh;
}

}  // namespace Host::Render
