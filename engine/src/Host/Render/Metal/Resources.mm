// The renderer's GPU resources: what the scene's textures, meshes and materials become on the Metal device, how they
// are made ahead of the first draw and how the ones of earlier level states are let go.
//   - Uploads: texture and mesh uploads, the sampler states of a texture's address modes, and gpuMaterial, which makes
//     the GPU form of one material layer (BasicRabbids, BasicOpaque, VertexLitTransparency, SelfIllum, SmogRabbids and,
//     through the setup functions, SplashRabbids, K3D_material_Refraction, SkyMat and CrackDirt).
//   - The lists of layers a material has in each pass (drawn layers, refraction, LDR bloom, post-process mask, shadow).
//   - The preparation over the loading frames (warmKitVisual, warmMaterial, rawTexture).
//   - The sweep: the resources of the level states before the current one go (sweepBegin, sweepStep, sweepRun).
// Was: resources.mm, resource_sweep.mm.
// Specified by docs/formats/material.md, docs/formats/postprocess.md, lighting.md (Gamma) and
// docs/performance_report.md (F6, the sweep). Folded together in wave 4 from the files above.

#include <CoreFoundation/CoreFoundation.h>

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

// The key of a GpuMaterial in the cache: the layer index above the .mta key.
constexpr u32 kLayerIndexShift = 32;

// The forward blend modes 1..4 (BasicRabbids +0x58, blend states 0x25..0x28).
constexpr u32 kForwardBlendModeFirst = 1;
constexpr u32 kForwardBlendModeLast = 4;

// DrawUniforms.features[3] / .features2[0]: the normal map variant and the instance colour bits (key builder 0x4FFDC0).
constexpr u32 kFeatureNormalMap = 1;  // USE_NORMALMAP
constexpr u32 kFeatureNormalMapBc5 = 2;  // USE_NORMALMAP_BC5
constexpr u32 kFeatureInstanceColor = 2;  // USE_INSTANCECOLOR
constexpr u32 kFeatureInstanceColor2 = 4;  // USE_INSTANCECOLOR2

// The spot shadow pass's mask threshold of a CastShadowOnly layer (0x4FADE0).
constexpr f32 kCastShadowOnlyAlphaThreshold = 0.5f;

constexpr int kColourChannels = 4;

// SplashRabbids (0x5017C0 compile step, 0x503250 key builder, 0x503580 update).
// Its texture slots (slot 0 diffuse, 1 normal map, 2 encoded map; the refraction layers follow).
constexpr size_t kSfxRefractionSlot1 = 3;
constexpr size_t kSfxRefractionSlot2 = 4;

// Its blend modes (SplashParams::blendMode): 0 G-buffer, 1 alpha, 2 premultiplied, 3 additive, 4 One/One.
constexpr u32 kSfxBlendGBuffer = 0;
constexpr u32 kSfxBlendAlpha = 1;
constexpr u32 kSfxBlendAdditive = 3;

constexpr int kSfxCurveCount = 4;  // threshold, opacity, U, V
constexpr int kSfxCurveTableRows = 3;  // the 3 x float4 of curveTable
constexpr int kSfxAxisCount = 3;  // noise X, Y, Z
constexpr int kSfxUvMapperCount = 3;  // mat_UV1..3
constexpr f32 kSfxDefaultClockWrap = 256.0f;  // the clock wraps at 256 s unless the period flag gives its own
constexpr f32 kInverseTwoPi = 0.15915494f;  // 1 / 2 pi
constexpr f32 kSfxNoiseNegativeLimit = -100000.0f;  // f4_NoiseIntensity.w without the positive-only flag
constexpr f32 kSfxForwardSpecIntensityScale = 4.0f;  // PS_MatConst: the specular intensity of a forward layer
constexpr f32 kSfxGBufferSpecPowerScale = 0.01f;  // PS_MatConst: the specular power of the G-buffer layer
constexpr f32 kSfxCubeIntensityScale = 0.25f;  // PS_MatConst: the cube intensity

// The first samples of a curve become the 4 linear segments of curveTable (0x502560).
constexpr size_t kCurveSampleCount = 5;
constexpr int kCurveSegmentCount = 4;
constexpr f32 kCurveMinSegmentWidth = 1e-7f;  // a segment narrower than this has no slope

// SkyMat's PS_ElemConst registers (0x4D6740): c0 colour up, c1 colour down, c2 the gradient, c3 the sun direction,
// c4 the sun, c5 the halo, c6 the sun and halo powers and the hardness, c7 the back colour; c8..c15 four texture
// layers, each a scale register then a colour register.
constexpr int kSkyColorUp = 0;
constexpr int kSkyColorDown = 1;
constexpr int kSkyGradient = 2;
constexpr int kSkySunDirection = 3;
constexpr int kSkySun = 4;
constexpr int kSkyHalo = 5;
constexpr int kSkyPowers = 6;
constexpr int kSkyColorBack = 7;
constexpr int kSkyFirstLayer = 8;
constexpr int kSkyLayerCount = 4;

// GpuMaterial::skyFlags above the four layer bits (bits 0-3 USE_LAYER0..3).
constexpr u32 kSkyFlagSun = 0x10;  // USE_SKY_SUN
constexpr u32 kSkyFlagHalo = 0x20;  // USE_HALO
constexpr u32 kSkyFlagColorBack = 0x40;  // USE_COLORBACK
constexpr f32 kSkyMinIntensity = 0.001f;  // a sun or halo this dim is left out
constexpr f32 kSkyBackColorTolerance = 0.01f;  // the back colour counts when a channel differs from white by more

// CrackDirt (0x4EFF50): its texture slots, GpuMaterial::decalTargets bits and the blend modes of its class (+0x198).
constexpr size_t kDecalSlotDiffuse = 0;
constexpr size_t kDecalSlotSpecular = 2;
constexpr size_t kDecalSlotBump = 3;
constexpr u32 kDecalTargetAlbedo = 1;
constexpr u32 kDecalTargetLightParams = 2;
constexpr u32 kDecalTargetNormal = 4;
constexpr u32 kDecalBlendClassAdditive = 5;
constexpr u32 kDecalBlendClassMultiply = 0xB;

// Letting go of the resources of earlier level states (sweepStep).
constexpr u32 kSweepAfterFrames = 90;  // 1.5 s of a state: what its first moments draw is in the lists

// What a CFGetRetainCount says of a texture only the cache holds.
constexpr CFIndex kRetainCountOfCacheOnly = 1;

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

// Layers that never draw into the scene colour, so the scene's layer loop (drawnLayers) leaves them out:
// - their own buffers: CastShadowOnly (pass mask 2, 0x4FB020: the spot shadow maps only), PostProcessMask
//   (0x80000: the post chain's mask texture, 0x4B8950; docs/formats/postprocess.md, OT-0147) and LDRBloom
//   (0x100000: the bloom's batch buffer, AmbientOcclusionBloom.mm);
// - the transparency list's in the exe (pass mask 8) but bound by no visible part: SimpleSprite (the HUD and
//   font sprites; the STR text draws its own quads, str.mm) and PixelLitTransparency (Glass.mta and
//   LD_Crystal.mta, on level-design parts hidden at load): the census in docs/formats/material.md, T351;
// - a class the loader couldn't read (undecoded Refraction or SmogRabbids): never in the colour either.
bool Renderer::Impl::neverInSceneColour(const LyN::K3D::MaterialLayer& layer) {
    const std::string& className = layer.className;
    if (className == "CastShadowOnly" || className == "PostProcessMask" || className == "LDRBloom") return true;
    if (className == "SimpleSprite" || className == "PixelLitTransparency") return true;
    return !layer.classDecoded && (className == "Refraction" || className == "SmogRabbids");
}

// The layers of a material that draw: every active layer, each its own draw (the layer
// loop 0x5A6EA0 skips layers whose draw flag 0x4D3DE0 cleared, i.e. inactive ones). Every class of the
// shipped data is decoded (OT-0144; the one name the exe has no class for ends the material's layers,
// k3d::Material::unregisteredClass), so the white opaque stand-in for an undecoded base layer is only for a
// class the loader couldn't read. -1 = the fallback material (no .mta).
std::vector<int> Renderer::Impl::drawnLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> layerIndices;
    auto material = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!material || material->layers.empty()) {
        layerIndices.push_back(-1);
        return layerIndices;
    }

    for (size_t i = 0; i < material->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& layer = material->layers[i];
        if (layer.inactive) continue;
        if (neverInSceneColour(layer)) continue;
        if (!layer.classDecoded && i != 0) continue;
        if (layer.isClass("Refraction")) continue;  // the perturbation texture only (refractionLayers)
        layerIndices.push_back(int(i));
        if (firstLayerOnly) break;
    }

    return layerIndices;
}

// The layers of a material in the refraction list: the active K3D_material_Refraction layers
// with a distortion map (their pass mask, 0x4F4FB0, has 0x10 only then: 0x4F48D0 clears
// +0x108 without a map).
std::vector<const GpuMaterial*> Renderer::Impl::refractionLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<const GpuMaterial*> layerMaterials;
    auto material = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!material) return layerMaterials;

    for (size_t i = 0; i < material->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& layer = material->layers[i];
        if (layer.inactive || !layer.isClass("Refraction")) continue;
        const GpuMaterial* gpu = gpuMaterial(mtaKey, int(i), assets);
        if (gpu->refraction) layerMaterials.push_back(gpu);
    }

    return layerMaterials;
}

// The layers of a material in the LDR bloom list: its active K3D_material_LDRBloom layers (pass mask 0x100000,
// 0x4F1830, the view's list +0x12D0).
std::vector<const GpuMaterial*> Renderer::Impl::ldrBloomLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<const GpuMaterial*> layerMaterials;
    auto material = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!material) return layerMaterials;

    for (size_t i = 0; i < material->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& layer = material->layers[i];
        if (layer.inactive || !layer.isClass("LDRBloom")) continue;
        layerMaterials.push_back(gpuMaterial(mtaKey, int(i), assets));
    }

    return layerMaterials;
}

// The layers of a material in the post-process mask list: its active K3D_material_PostProcessMask layers (pass mask
// 0x80000, set by its constructor 0x4F3BC0 and kept by 0x4F4280 while its enable +0x180 is set, the class's default;
// the view's list +0x12E4). The layer indices, drawn with gpuMaterial into the mask texture (PostProcessing.mm).
std::vector<int> Renderer::Impl::postProcessMaskLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> layerIndices;
    auto material = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!material) return layerIndices;

    for (size_t i = 0; i < material->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& layer = material->layers[i];
        if (!layer.inactive && layer.isClass("PostProcessMask") && layer.postProcessMask.enabled)
            layerIndices.push_back(int(i));
    }

    return layerIndices;
}

// The layers of a material in the spot shadow maps only: its active K3D_material_CastShadowOnly layers (pass
// mask 2, 0x4FB020). The layer indices, drawn with gpuMaterial into the shadow lists (scene.mm, visual_items.mm).
std::vector<int> Renderer::Impl::castShadowOnlyLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> layerIndices;
    auto material = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!material) return layerIndices;

    for (size_t i = 0; i < material->layers.size(); i++)
        if (!material->layers[i].inactive && material->layers[i].isClass("CastShadowOnly"))
            layerIndices.push_back(int(i));

    return layerIndices;
}

// The GPU form of one layer of a .mta, made once and cached by (layer index, .mta key). The layer's own class steps
// run in this order: BasicRabbids (forward flags, rim, normal map, RGBAO, UV1 params), then one of BasicOpaque /
// VertexLitTransparency / SelfIllum, SmogRabbids, the class's own setup (CrackDirt, SkyMat, SplashRabbids, Refraction,
// Projector, LDRBloom, PostProcessMask, else the plain diffuse) and the spot shadow mask. The function stays whole
// (about 130 lines): the steps read and fill one GpuMaterial through Renderer::Impl's texture cache, which is private
// to Renderer, and a step function in this file could only reach it as a member declared in RendererImpl.h.
const GpuMaterial* Renderer::Impl::gpuMaterial(u32 mtaKey, int layerIndex, LyN::K3D::Assets& assets) {
    if (!mtaKey || layerIndex < 0) return &fallbackMaterial;

    const u64 cacheKey = (u64(u32(layerIndex)) << kLayerIndexShift) | mtaKey;
    if (auto it = materials.find(cacheKey); it != materials.end()) return &it->second;

    GpuMaterial gpu = fallbackMaterial;
    auto material = assets.material(mtaKey);
    if (material && size_t(layerIndex) < material->layers.size()) {
        const LyN::K3D::MaterialLayer& layer = material->layers[layerIndex];
        gpu.alpha = layer.alpha;
        if (const LyN::K3D::MaterialLayer* basic = layer.isClass("BasicRabbids") ? &layer : nullptr) {
            gpu.alphaThreshold = basic->alphaThreshold;
            if (basic->blendMode >= kForwardBlendModeFirst && basic->blendMode <= kForwardBlendModeLast)
                gpu.blendMode = basic->blendMode;

            namespace BasicFlags = LyN::K3D::BasicRabbidsFlags;
            gpu.forwardFlags =
                basic->classFlags & (BasicFlags::kSmog | BasicFlags::kFog | BasicFlags::kDiffuseLighting |
                                     BasicFlags::kSpecularLighting | BasicFlags::kBoxEnv | BasicFlags::kAlphaTest);
            basic->diffuseMultiplier(gpu.diffuseMultiplier);
            gpu.basicRabbids = true;
            if (!basic->slotParams.empty()) gpu.diffuseIntensity = basic->slotParams[0].intensity;
            gpu.rimParams[0] = basic->rimPower();
            gpu.rimParams[1] = basic->rimMul();
            gpu.rimParams[2] = basic->rim[2];
            gpu.rimParams[3] = basic->specCubeIntensity();
            gpu.features[2] = (basic->classFlags & BasicFlags::kRim) ? 1 : 0;

            // key builder 0x4FFDC0: USE_INSTANCECOLOR2 wins over USE_INSTANCECOLOR
            if (basic->classFlags & BasicFlags::kInstanceColor2) {
                gpu.features2[0] = kFeatureInstanceColor2;
            } else if (basic->classFlags & BasicFlags::kInstanceColor) {
                gpu.features2[0] = kFeatureInstanceColor;
            }

            if (u32 key = basic->normalMapKey()) {  // the G-buffer drops it with ZD_PC_NORMALS (drawItem)
                if (auto asset = assets.texture(key)) {
                    gpu.normalMap = texture(key, assets);

                    // USE_NORMALMAP_BC5 when the map is BC5 (key builder 0x4FFDC0)
                    if (gpu.normalMap)
                        gpu.features[3] =
                            asset->data.format == LyN::K3D::PixelFormat::BC5 ? kFeatureNormalMapBc5 : kFeatureNormalMap;
                }
            }

            if (u32 key = basic->rgbaoKey()) {
                gpu.rgbao = texture(key, assets);
                if (gpu.rgbao) {
                    gpu.features[0] = basic->rgbaoMode;
                    gpu.features[1] = (basic->classFlags & BasicFlags::kUv2Details) ? 1 : 0;
                }
            }

            if (u32 texKey = basic->uv1ParamsKey()) gpu.uv1Params = texture(texKey, assets);
        }

        if (layer.isClass("BasicOpaque")) {
            gpu.basicOpaque = true;
            gpu.basicXyzMapping = layer.basicOpaque.xyzMapping != 0;
            gpu.basicUv = layer.basicOpaque.uv[0];
            std::copy(std::begin(layer.basicOpaque.color), std::end(layer.basicOpaque.color), gpu.diffuseMultiplier);
            std::copy(std::begin(layer.basicOpaque.lightParams), std::end(layer.basicOpaque.lightParams),
                      gpu.basicLightParams);
            std::copy(std::begin(gpu.basicLightParams), std::end(gpu.basicLightParams), gpu.rimParams);
        } else if (layer.isClass("VertexLitTransparency")) {
            gpu.vertexTransparency = true;
            gpu.vertexNoLighting = layer.vertexTransparency.noLighting != 0;
            gpu.alpha = LyN::K3D::AlphaMode::Blend;
            gpu.blendMode = 1;  // shipped bus windows and trail: alpha blend (0x4F6930 / 0x4AB7F0)
            std::copy(std::begin(layer.vertexTransparency.color), std::end(layer.vertexTransparency.color),
                      gpu.diffuseMultiplier);
            std::copy(std::begin(layer.vertexTransparency.selfIllum), std::end(layer.vertexTransparency.selfIllum),
                      gpu.vertexSelfIllum);
        } else if (layer.isClass("SelfIllum")) {
            gpu.selfIllum = true;
            {
                // the item's flags take the layer's pass mask (0x4F5FA0, 0x4D0AB0): the lists of 0x4A93C0
                const u32 passMask = layer.selfIllum.passMask();
                gpu.selfIllumFinalShading = (passMask & LyN::K3D::MaterialLayer::SelfIllum::kPassGBuffer) &&
                                            (passMask & LyN::K3D::MaterialLayer::SelfIllum::kPassFinalShading);
                gpu.selfIllumUnlisted =
                    !(passMask & LyN::K3D::MaterialLayer::SelfIllum::kPassTransparency) && !gpu.selfIllumFinalShading;
            }
            gpu.alpha = LyN::K3D::AlphaMode::Blend;  // tech_RenderSelfIllum draws directly into the scene target
            std::copy(std::begin(layer.selfIllum.diffuseColor), std::end(layer.selfIllum.diffuseColor),
                      gpu.selfIllumColor);
            for (int channel = 0; channel < kColourChannels; channel++) {
                gpu.diffuseMultiplier[channel] = gpu.selfIllumColor[channel];
                gpu.selfIllumMaskColor[channel] = layer.selfIllum.maskColor[channel] * layer.selfIllum.maskIntensity *
                                                  layer.selfIllum.colorMultiplier;
            }

            gpu.diffuseMultiplier[3] *= layer.selfIllum.intensity;  // 0x4F5821: +0x58 scales alpha only
            gpu.selfIllumThreshold = layer.selfIllum.opacityThreshold;
            gpu.selfIllumOpacityMask =
                layer.selfIllum.opacityMask && !layer.selfIllum.field5C && layer.slotKey(0) &&
                layer.selfIllum.blendState == LyN::K3D::MaterialLayer::SelfIllum::kDefaultBlendState;  // 0x1B
            gpu.selfIllumMask = layer.slotKey(1) != 0;  // 0x4F57DE: +0x88, not +0x7C
            if (gpu.selfIllumMask && layer.slotKey(1)) gpu.selfIllumMaskTexture = texture(layer.slotKey(1), assets);
        }

        if (layer.isClass("SmogRabbids")) {
            gpu.smog = true;
            gpu.smogMode = layer.smog.mode;
            gpu.smogNoise[0] = layer.smog.noiseScale;
            gpu.smogNoise[1] = layer.smog.noiseSpeed;
            gpu.smogNoise[2] = layer.smog.noiseIntensity;
        }

        if (layer.isClass("CrackDirt") && layer.classVersion >= 7) {
            setupDecal(gpu, layer, assets);
        } else if (layer.isClass("SkyMat")) {
            setupSky(gpu, layer, assets);
        } else if (layer.isClass("SplashRabbids")) {
            setupSfx(gpu, layer, assets);
        } else if (layer.isClass("Refraction")) {
            setupRefraction(gpu, layer, assets);
        } else if (layer.isClass("Projector")) {
            setupProjector(gpu, layer, assets);
        } else if (layer.isClass("LDRBloom")) {
            setupLdrBloom(gpu, layer, assets);
        } else if (layer.isClass("PostProcessMask")) {
            setupPostProcessMask(gpu, layer, assets);
        } else if (!layer.textureSlots.empty() && layer.textureSlots[0]) {
            if (id<MTLTexture> diffuseTexture = texture(layer.textureSlots[0], assets)) {
                gpu.diffuse = diffuseTexture;
                gpu.diffuseSampler = textureSampler(layer.textureSlots[0], assets);
                if (layer.isClass("BasicRabbids") && (layer.classFlags & LyN::K3D::BasicRabbidsFlags::kAlphaTest)) {
                    const auto diffuseAsset = assets.texture(layer.textureSlots[0]);
                    gpu.diffuseDxt1 = diffuseAsset && diffuseAsset->data.format == LyN::K3D::PixelFormat::DXT1;
                    if (gpu.diffuseDxt1) gpu.forwardFlags |= GpuMaterial::kForwardDxt1Alpha;
                }
            }
        }

        // The layer's spot shadow mask (the class's +0x34, read by 0x4D3DE0): an alpha-tested
        // layer's diffuse (0x4FF6A0, 0x500D50), which the shadow pass tests with USE_MASK
        if (layer.isClass("BasicRabbids") || layer.isClass("SplashRabbids")) {
            const u32 flags = layer.isClass("SplashRabbids") ? layer.splash.flags : layer.classFlags;
            gpu.shadowMask = (flags & LyN::K3D::SplashFlags::kAlphaTest) && layer.slotKey(0) != 0;  // 0x40
        } else if (layer.isClass("CastShadowOnly")) {
            // The class's vt+0x34 (0x4FADE0, read by 0x4D3DE0 -> 0x4D3F80): the texture (+0x54) is the shadow pass's mask
            // only when the flags (+0x50) are exactly 1 (the enable +0x58 isn't read), with the threshold 0.5, the mask
            // scale 1 and no UV transform; otherwise the shadow draw is solid (0x5A8A00: shadowMap.fx tech_ShadowMapDB
            // without USE_MASK). The shipped layer has no texture and flags 0
            gpu.shadowMask = layer.castShadowOnly.flags == 1 && layer.slotKey(0) != 0;
            gpu.alphaThreshold = kCastShadowOnlyAlphaThreshold;
        }
    }

    return &materials.emplace(cacheKey, gpu).first->second;
}

// 0x502560: a curve as 3 x float4 for ComputeCurve: its first five samples (the last one
// repeated) as four linear segments. x is the sample's own 0..1 position, y is scaled to the
// curve's range; without a curve, the value at x = 0, 0.25, 0.5, 0.75, 1.
void Renderer::Impl::curveTable(const LyN::K3D::Curve* curve, f32 value, f32 out[3][4]) {
    f32 x[kCurveSampleCount] = {0, 0.25f, 0.5f, 0.75f, 1};
    f32 y[kCurveSampleCount] = {value, value, value, value, value};
    if (curve && !curve->samples.empty()) {
        for (size_t i = 0; i < kCurveSampleCount; i++) {
            const LyN::K3D::Curve::Sample& sample = curve->samples[std::min(i, curve->samples.size() - 1)];
            x[i] = sample.x;
            y[i] = sample.y * (curve->maxY - curve->minY) + curve->minY;
        }
    }

    for (int k = 0; k < kCurveSegmentCount; k++) {
        const f32 dx = x[k + 1] - x[k];
        const f32 slope = std::fabs(dx) > kCurveMinSegmentWidth ? (y[k + 1] - y[k]) / dx : 0.0f;
        out[0][k] = slope;
        out[1][k] = y[k] - x[k] * slope;
    }

    out[2][0] = x[1];
    out[2][1] = x[2];
    out[2][2] = x[3];
    out[2][3] = 0;
}

// SplashRabbids: the textures, defines and constants of its compile step (0x5017C0) and key
// builder (0x503250). The steps are, in order: the textures, the defines (feature bits), VS_MatConst, PS_MatConst. The
// function stays whole (about 135 lines) for the same reason as gpuMaterial: its steps need Renderer::Impl's
// private texture cache and no header of this wave may gain a member.
void Renderer::Impl::setupSfx(GpuMaterial& gpu, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets) {
    auto sharedSfx = std::make_shared<SfxMaterial>();
    SfxMaterial& sfx = *sharedSfx;
    const LyN::K3D::SplashParams& params = sfx.p = layer.splash;

    sfx.frozen = layer.inactive;
    const u32 flags = params.flags;
    const u32 blend = params.blendMode;
    namespace SplashFlags = LyN::K3D::SplashFlags;
    sfx.lit = (flags & (SplashFlags::kDiffuseLighting | SplashFlags::kSpecularLighting)) != 0;
    sfx.refraction = (blend == kSfxBlendAlpha || blend == kSfxBlendAdditive) && params.refractionIntensity > 0 &&
                     layer.slotKey(kSfxRefractionSlot1);
    sfx.onlyRefract = sfx.refraction && params.onlyRefract;
    u32& features = sfx.features;

    // Textures: the diffuse only when enabled (else the default white); the normal map when
    // enabled and lit, or for the G-buffer; the refraction layer 2 whenever it has a key.
    sfx.diffuse = white;
    if (u32 key = layer.slotKey(0)) {
        if (id<MTLTexture> diffuseTexture = texture(key, assets)) {
            sfx.diffuse = diffuseTexture;
            sfx.diffuseSampler = textureSampler(key, assets);
        }
    }

    sfx.normal = sfx.encoded = sfx.refract1 = sfx.refract2 = white;
    if (u32 key = layer.slotKey(1); key && (sfx.lit || blend == kSfxBlendGBuffer)) {
        if (auto asset = assets.texture(key)) {
            if (id<MTLTexture> normalTexture = texture(key, assets)) {
                sfx.normal = normalTexture;
                features |= Sfx::kBump;
                if (asset->data.format == LyN::K3D::PixelFormat::BC5) features |= Sfx::kBc5;  // format byte 32
            }
        }
    }

    if (u32 key = layer.slotKey(2)) {
        if (id<MTLTexture> encodedTexture = texture(key, assets)) {
            sfx.encoded = encodedTexture;
            features |= Sfx::kEncoded;
        }
    }

    if (sfx.refraction) {
        if (id<MTLTexture> refractTexture = texture(layer.textureSlots[kSfxRefractionSlot1], assets))
            sfx.refract1 = refractTexture;
        features |= Sfx::kRefraction1;
        if (layer.textureSlots[kSfxRefractionSlot2]) {  // its enable flag is ignored (0x5017C0: +0xD8 != 0)
            if (id<MTLTexture> refractTexture = texture(layer.textureSlots[kSfxRefractionSlot2], assets))
                sfx.refract2 = refractTexture;
            features |= Sfx::kRefraction2;
        }

        if (blend == kSfxBlendAdditive) features |= Sfx::kRefractionAddAlpha;
        if (params.refractionMask) features |= Sfx::kRefractionMask;
    }

    // Defines
    if (flags & SplashFlags::kAnimatedTexture) {
        features |= Sfx::kAnimatedTexture;
        if (flags & SplashFlags::kAnimatedBlend) features |= Sfx::kAnimatedBlend;
        if (params.animLines != 1.0f) features |= Sfx::kAnimatedLines;
    }

    if (flags & SplashFlags::kParticleTime) features |= Sfx::kParticleTime;

    // USE_UV_TRANSFORM: the draw's UV block has a mapper with modifiers (or planar), 0x5A5190
    if (params.uv[0].transforms() ||
        (sfx.refraction &&
         (params.uv[1].transforms() || (layer.textureSlots[kSfxRefractionSlot2] && params.uv[2].transforms()))))
        features |= Sfx::kUvTransform;

    // USE_PLANAR1 / USE_PLANAR2 (0x5A49D0 from 0x5A57C0's per-mapper flags): mapper 0, and
    // mapper 1 (the refraction layers; mapper 2 has no define and follows mapper 1's). The
    // identity and world gizmos are projected (UvMapper::planarProjected; the world one per
    // draw in sfxUniforms), the unshipped others would stay on the mesh UVs.
    if (params.uv[0].planarProjected()) features |= Sfx::kPlanar1;
    if (sfx.refraction && params.uv[1].planarProjected()) features |= Sfx::kPlanar2;
    if (flags & SplashFlags::kAlphaTest) features |= Sfx::kAlphaTest;
    if (flags & SplashFlags::kNoVertexRgb) features |= Sfx::kNoVertexRgb;
    if (params.spriteLighting == 1 || params.spriteLighting == 2) features |= Sfx::kSpriteHalfNormal;
    if (params.spriteLighting == 2) features |= Sfx::kSpriteNoNormal;
    if (params.noiseIntensity[0] != 0) features |= Sfx::kNoiseX;
    if (params.noiseIntensity[1] != 0) features |= Sfx::kNoiseY;
    if (params.noiseIntensity[2] != 0) features |= Sfx::kNoiseZ;
    if (params.uv2Details) features |= Sfx::kUv2Details;
    if (flags & SplashFlags::kNearFade) features |= Sfx::kNearFade;
    if (flags & SplashFlags::kAngularFade) features |= Sfx::kAngularFade;
    if (blend != kSfxBlendGBuffer) {  // tech_Forward only
        if (flags & SplashFlags::kDiffuseLighting) features |= Sfx::kDiffuseLighting;
        if (flags & SplashFlags::kSpecularLighting) features |= Sfx::kSpecularLighting;
        if ((flags & SplashFlags::kBoxEnv) && (flags & SplashFlags::kSpecularLighting)) features |= Sfx::kBoxEnv;
        if (flags & SplashFlags::kLightingToAlpha) features |= Sfx::kLightingToAlpha;
        if (flags & SplashFlags::kInstanceColor) features |= Sfx::kInstanceColor;
        if (flags & SplashFlags::kDepthTransparency) features |= Sfx::kDepthTransparency;
    }

    if (sfx.onlyRefract)  // tech_OnlyRefract strips the lighting, bump and encoded defines
        features &= ~(Sfx::kDiffuseLighting | Sfx::kSpecularLighting | Sfx::kBump | Sfx::kEncoded | Sfx::kBoxEnv);

    // VS_MatConst
    const f32 columns = params.animColumns;
    const f32 lines = params.animLines;
    sfx.anim[0] = columns * lines;
    sfx.anim[1] = 1.0f / columns;
    sfx.anim[2] = (flags & SplashFlags::kClockPeriod) ? params.period : kSfxDefaultClockWrap;
    sfx.anim[3] = params.animSpeed;
    sfx.animLines[0] = lines;
    sfx.animLines[1] = 1.0f / lines;
    sfx.animLines[2] = 1.0f / (columns * lines);
    for (int k = 0; k < kSfxAxisCount; k++) {
        sfx.noiseSpeed[k] = params.noiseSpeed[k];
        sfx.noiseIntensity[k] = params.noiseIntensity[k];
        sfx.noiseScale[k] = params.noiseScale[k] * kInverseTwoPi;  // 1 / 2 pi
    }

    sfx.noiseIntensity[3] = (flags & SplashFlags::kNoisePositive) ? 0.0f : kSfxNoiseNegativeLimit;
    sfx.noiseScale[3] = (flags & SplashFlags::kNoiseVertexRed) ? 1.0f : 0.0f;
    sfx.fades[0] = 1.0f / params.nearFade;
    sfx.fades[1] = -std::max(params.angularFade, 1.0f);
    for (int k = 0; k < kSfxCurveCount; k++)
        if (params.curves[k].key) sfx.curves[k] = assets.curve(params.curves[k].key);
    if (flags & SplashFlags::kParticleTime) {
        for (int k = 0; k < kSfxCurveCount; k++)
            curveTable(sfx.curves[k].get(), params.curves[k].value, &sfx.curveTables[kSfxCurveTableRows * k]);
    }

    // PS_MatConst
    sfx.params[0][0] = params.specIntensity * (blend != kSfxBlendGBuffer ? kSfxForwardSpecIntensityScale : 1.0f);
    sfx.params[0][1] = params.specPower * (blend == kSfxBlendGBuffer ? kSfxGBufferSpecPowerScale : 1.0f);
    sfx.params[0][2] = params.cubeBlur;
    sfx.params[0][3] = params.cubeIntensity * kSfxCubeIntensityScale;
    sfx.params[1][0] = 1.0f / columns;
    sfx.params[1][1] = -1.0f;
    sfx.params[1][2] = params.selfIllum;
    sfx.params[1][3] = params.depthFactor;
    std::copy(layer.slotParams[0].color, layer.slotParams[0].color + 4, sfx.color);
    sfx.refractParam[0] = layer.slotParams[kSfxRefractionSlot2].color[3];
    sfx.refractParam[1] = params.refractionIntensity;

    updateSfx(sfx, 0);
    gpu.sfx = sharedSfx;
    gpu.alpha = layer.alpha;
    sfxMaterials.push_back(sharedSfx);
}

// 0x503580, once per frame: the material clock (+0x50), wrapped at 256 s or the period,
// and f4_Curves from the curves at that clock. With USE_PARTICLE_TIME f4_Curves is zero (the
// shader evaluates the curves per vertex). The UV matrices come from the UV clock.
void Renderer::Impl::updateSfx(SfxMaterial& sfx, f32 dt) {
    namespace SplashFlags = LyN::K3D::SplashFlags;
    const LyN::K3D::SplashParams& params = sfx.p;
    if (params.flags & SplashFlags::kParticleTime) {
        std::fill(sfx.curvesNow, sfx.curvesNow + kSfxCurveCount, 0.0f);
    } else {
        if (!sfx.frozen) {
            if (params.flags & SplashFlags::kClockRuns) sfx.clock += dt;
            const f32 wrap = (params.flags & SplashFlags::kClockPeriod) ? params.period : kSfxDefaultClockWrap;
            if (wrap > 0)
                while (sfx.clock > wrap) sfx.clock -= wrap;
        }

        // The threshold and opacity curves (0, 1) hold their value without a curve; the U and V curves (2, 3) scroll
        // with the clock.
        for (int k = 0; k < kSfxCurveCount; k++) {
            if (sfx.curves[k]) {
                sfx.curvesNow[k] = sfx.curves[k]->evaluate(sfx.clock);
            } else {
                sfx.curvesNow[k] = k < 2 ? params.curves[k].value : params.curves[k].value * sfx.clock;
            }
        }
    }

    for (int i = 0; i < kSfxUvMapperCount; i++) LyN::K3D::uvMatrix(params.uv[i], uvClock, sfx.uvMat[i]);
}

// K3D_material_Refraction's draw setup (0x4F48D0): no draw without a distortion map (+0x100,
// enabled by +0x108). The mask goes on sampler 1 when it's set and enabled (+0x10C) and not
// read from the distortion map's alpha, else Internal/White (view+0x5C, 0x4818C0: 2x2, bytes
// 0xFF). USE_DISTO_ALPHA_CHANNEL_MASK when +0x110 is set or the mask is the distortion map
// itself with no UV modifier on either mapper, and the map is A8R8G8B8 or DXT5 (format 0 or
// 0xB); no shipped layer has it. USE_UV_TRANSFORM when either mapper transforms (0x4F4850,
// 0x5A5190); USE_ANIMATED_TEXTURE / _BLEND from +0x124.
void Renderer::Impl::setupRefraction(GpuMaterial& gpu, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets) {
    const LyN::K3D::MaterialLayer::Refraction& refractionData = layer.refraction;
    auto bumpAsset = layer.slotKey(0) ? assets.texture(layer.textureSlots[0]) : nullptr;
    id<MTLTexture> bump = bumpAsset ? texture(layer.textureSlots[0], assets) : nil;

    if (!bump) return;

    auto refraction = std::make_shared<RefractionMaterial>();
    refraction->bump = bump;
    refraction->mask = white;
    const bool sameMap = layer.slotKey(1) && layer.textureSlots[1] == layer.textureSlots[0] &&
                         refractionData.uv[0].modifiers.empty() && refractionData.uv[1].modifiers.empty();
    const LyN::K3D::PixelFormat bumpFormat = bumpAsset->data.format;
    const bool alphaMask = (refractionData.alphaMask || sameMap) &&
                           (bumpFormat == LyN::K3D::PixelFormat::A8R8G8B8 || bumpFormat == LyN::K3D::PixelFormat::DXT5);

    if (alphaMask) {
        refraction->features |= Refr::kAlphaMask;
    } else if (u32 key = layer.slotKey(1)) {
        if (id<MTLTexture> maskTexture = texture(key, assets)) refraction->mask = maskTexture;
    }

    if (refractionData.uv[0].transforms() || refractionData.uv[1].transforms())
        refraction->features |= Refr::kUvTransform;
    if (refractionData.animFlags & 1) {
        refraction->features |= Refr::kAnimatedTexture;
        if (refractionData.animFlags & 2) refraction->features |= Refr::kAnimatedBlend;
    }

    refraction->intensity = refractionData.intensity;
    refraction->columns = refractionData.animColumns;
    refraction->speed = refractionData.animSpeed;
    refraction->uv[0] = refractionData.uv[0];
    refraction->uv[1] = refractionData.uv[1];

    // refraction_3DPass.hlsl takes the mesh UVs: the PC cache has no variant with USE_PLANAR1/2,
    // and no shipped Refraction mapper is planar with a gizmo the engine projects (refract.mta's
    // has gizmo 2), so uvMatrix must not return a planar mapper's position rows here.
    for (LyN::K3D::UvMapper& mapper : refraction->uv)
        if (mapper.planarProjected()) mapper.type = 0;
    gpu.refraction = std::move(refraction);
}

// SkyMat: the shader key (0x4D6C20) and PS_ElemConst (0x4D6740). There's no sun light in
// what the engine draws, so the sun direction is the default (0, 0, 1).
void Renderer::Impl::setupSky(GpuMaterial& gpu, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets) {
    const LyN::K3D::MaterialLayer::Sky& sky = layer.sky;
    gpu.sky = true;
    auto setRegister = [&](int reg, f32 x, f32 y, f32 z, f32 w) {
        gpu.skyConst[reg][0] = x;
        gpu.skyConst[reg][1] = y;
        gpu.skyConst[reg][2] = z;
        gpu.skyConst[reg][3] = w;
    };

    auto setColor = [&](int reg, const f32 color[4]) { setRegister(reg, color[0], color[1], color[2], color[3]); };
    setColor(kSkyColorUp, sky.colorUp);
    setColor(kSkyColorDown, sky.colorDown);
    const f32 range = sky.slope[1] - sky.slope[0];
    setRegister(kSkyGradient, 1.0f / range, -sky.slope[0] / range, 0, 0);
    setRegister(kSkySunDirection, 0, 0, 1, 0);
    setRegister(kSkySun, sky.sunColor[0], sky.sunColor[1], sky.sunColor[2], sky.sunIntensity);
    setRegister(kSkyHalo, sky.haloColor[0], sky.haloColor[1], sky.haloColor[2], sky.haloIntensity);
    setRegister(kSkyPowers, sky.sunPower, sky.haloPower, 1.0f + 2.0f * sky.sunHardness, -sky.sunHardness);
    setRegister(kSkyColorBack, sky.colorBack[0], sky.colorBack[1], sky.colorBack[2], sky.backPower);
    for (int i = 0; i < kSkyLayerCount; i++) {
        // the scroll never advances
        setRegister(kSkyFirstLayer + 2 * i, 0, 0, sky.layers[i].scale[0], sky.layers[i].scale[1]);
        setColor(kSkyFirstLayer + 1 + 2 * i, sky.layers[i].color);
        if (sky.textureEnable[i] && sky.textures[i]) {
            gpu.skyLayers[i] = texture(sky.textures[i], assets);
            if (gpu.skyLayers[i]) gpu.skyFlags |= 1u << i;
        }
    }

    if (sky.sunHaloEnable && sky.sunIntensity > kSkyMinIntensity) gpu.skyFlags |= kSkyFlagSun;
    if (sky.sunHaloEnable && sky.haloIntensity > kSkyMinIntensity) gpu.skyFlags |= kSkyFlagHalo;
    const bool backColourIsNotWhite = std::fabs(sky.colorBack[0] - 1) > kSkyBackColorTolerance ||
                                      std::fabs(sky.colorBack[1] - 1) > kSkyBackColorTolerance ||
                                      std::fabs(sky.colorBack[2] - 1) > kSkyBackColorTolerance;

    if (backColourIsNotWhite && sky.backEnable) gpu.skyFlags |= kSkyFlagColorBack;
    if (Gear::traceOn(Gear::Channel::Sky))
        Gear::traceWrite(Gear::Channel::Sky, "sky material: flags %X, layer 0 texture %08X (%s)\n", gpu.skyFlags,
                         sky.textures[0], gpu.skyLayers[0] ? "loaded" : "none");
}

// CrackDirt: the textures, key flags and constants its draw setup (0x4EFF50) picks.
void Renderer::Impl::setupDecal(GpuMaterial& gpu, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets) {
    const auto& crackDirt = layer.crackDirt;
    gpu.decal = true;
    auto slotTexture = [&](size_t slot) -> std::shared_ptr<const LyN::K3D::Assets::Texture> {
        if (!layer.textureSlots[slot] || !layer.slotParams[slot].enabled) return nullptr;
        return assets.texture(layer.textureSlots[slot]);
    };

    if (auto diffuseAsset = slotTexture(kDecalSlotDiffuse)) {  // USE_DIFFUSE (+ DXT1_DIFFUSE)
        gpu.diffuse = texture(layer.textureSlots[kDecalSlotDiffuse], assets);
        gpu.diffuseSampler = textureSampler(layer.textureSlots[kDecalSlotDiffuse], assets);
        gpu.decalTargets |= kDecalTargetAlbedo;
        gpu.features2[1] |= 1;
        gpu.features2[3] = diffuseAsset->data.format == LyN::K3D::PixelFormat::DXT1 ? 1 : 0;
    }

    if (slotTexture(kDecalSlotSpecular)) {  // USE_SPECULAR
        gpu.uv1Params = texture(layer.textureSlots[kDecalSlotSpecular], assets);
        gpu.decalTargets |= kDecalTargetLightParams;
        gpu.features2[1] |= 2;
    }

    if (auto bumpAsset = slotTexture(kDecalSlotBump)) {  // USE_BUMP (+ USE_NORMALMAP_BC5)
        gpu.normalMap = texture(layer.textureSlots[kDecalSlotBump], assets);
        gpu.decalTargets |= kDecalTargetNormal;
        gpu.features[3] =
            bumpAsset->data.format == LyN::K3D::PixelFormat::BC5 ? kFeatureNormalMapBc5 : kFeatureNormalMap;
    }

    layer.diffuseMultiplier(gpu.decalDiffuse);
    if ((gpu.decalTargets & kDecalTargetLightParams) && !(gpu.decalTargets & kDecalTargetAlbedo))
        gpu.decalDiffuse[0] = gpu.decalDiffuse[1] = 1;
    gpu.decalSpecular[0] = -1;
    gpu.decalSpecular[1] = crackDirt.hardnessCenter - crackDirt.hardnessWidth;
    gpu.decalSpecular[2] = crackDirt.hardnessCenter + crackDirt.hardnessWidth;
    gpu.decalSpecular[3] = crackDirt.noiseScale;
    gpu.decalAlpha[0] = crackDirt.noiseOffset;
    gpu.decalAlpha[1] = crackDirt.noiseStrength;
    gpu.decalAlpha[2] = -1;
    gpu.decalAlpha[3] = crackDirt.alpha;
    gpu.fadeNear = crackDirt.fadeNear;
    gpu.fadeFar = crackDirt.fadeFar;
    gpu.uvScale[0] = crackDirt.uvScale[0];
    gpu.uvScale[1] = crackDirt.uvScale[1];
    if (crackDirt.blendMode == kDecalBlendClassAdditive) gpu.decalBlend = 1;
    if (crackDirt.blendMode == kDecalBlendClassMultiply) {
        gpu.decalBlend = 2;
        gpu.features2[2] = 1;  // UNBIAS_ALBEDO
    }
}

// A visual of an object the gamecode spawns (Scene::kitVisuals), prepared as collectVisualItems makes it the
// first time one shows (visual_items.mm): its mesh (the skinned vertices with their blend data for a skinned
// mesh, else the rigid mesh), then, as further steps of the prewarm, the materials of its parts' list. The
// mesh and the material steps are the ones that took 17 to 28 ms of a frame.
void Renderer::Impl::warmKitVisual(u32 viiKey, LyN::K3D::Assets& assets) {
    auto visualInstance = assets.visualInstance(viiKey);
    if (!visualInstance || !visualInstance->visualKey) return;

    auto mesh = assets.mesh(visualInstance->visualKey);
    if (!mesh || (!mesh->materialListKey && !visualInstance->materialListKey)) return;

    const bool skinned = !mesh->skinned.vertices.empty();
    const LyN::K3D::RenderMesh& renderMesh = skinned ? mesh->skinned : mesh->render;
    if (renderMesh.vertices.empty()) return;

    if (skinned) {
        uploadSkinnedMesh(visualInstance->visualKey, renderMesh);
        sweepCandidates.skinnedMeshes.erase(visualInstance->visualKey);
    } else {
        uploadMesh(visualInstance->visualKey, *mesh);
        sweepKeepMesh(visualInstance->visualKey);
    }

    const u32 listKey = visualInstance->materialListKey ? visualInstance->materialListKey : mesh->materialListKey;
    auto list = listKey ? assets.materialList(listKey) : nullptr;
    if (!list) return;

    for (u32 mtaKey : *list)
        if (mtaKey) warmKitMaterials.push_back(mtaKey);
}

// A material the level draws, made as the first draw would (scene.mm, addInstance): each layer it draws with, and
// its refraction layers. A kit's material (Scene::kitVisuals) leaves its SplashRabbids layers: their clock runs
// from the moment they are made (updateSfx), which for the zombies' is the first draw, as it always was.
void Renderer::Impl::warmMaterial(u32 mtaKey, LyN::K3D::Assets& assets, bool kit) {
    const auto material = assets.material(mtaKey);
    for (int layer : drawnLayers(mtaKey, assets)) {
        if (kit && material && size_t(layer) < material->layers.size() &&
            material->layers[layer].isClass("SplashRabbids"))
            continue;
        gpuMaterial(mtaKey, layer, assets);
        sweepKeepMaterial(mtaKey, layer);
    }

    refractionLayers(mtaKey, assets);
    ldrBloomLayers(mtaKey, assets);
    for (int layer : postProcessMaskLayers(mtaKey, assets)) gpuMaterial(mtaKey, layer, assets);
    if (material)
        for (size_t layer = 0; layer < material->layers.size(); layer++) sweepKeepMaterial(mtaKey, int(layer));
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

// Letting go of the resources of the level states before the current one. A level state loads its
// meshes, materials and textures into the renderer's caches (resources.mm) and, until now, they stayed
// for ever: after the subway door's load the footprint fell 24 MB of 2.3 GB (docs/performance_report.md,
// F6). A resource is made again from the archive when something asks for it, byte for byte, so what a
// state no longer uses can go; the draw lists and the emitters hold the GPU resources by pointer, so the
// sweep goes by what they hold and not by when something was last looked up.
//
// The order of things:
//   1. sweepBegin, when a state's resources start to be prepared (the loader's prewarm, or setScene when
//      nothing prepared them): every cached material, mesh and texture is a candidate, and the Assets'
//      caches start a new generation.
//   2. The prewarm and setScene strike off what the state asks for (sweepKeep*).
//   3. Some frames after the state is set (sweepStep), sweepRun lets go of the candidates that no draw
//      or emitter holds. Textures go with the materials that held them (a texture only the cache holds
//      has a retain count of one). SplashRabbids materials stay: their clock runs from the moment they
//      are made (updateSfx), and making one again would start it over.
void Renderer::Impl::sweepBegin(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    if (sweepScene == &scene) return;  // (the prewarm began it, setScene follows)

    sweepScene = &scene;
    for (const auto& [key, material] : materials) sweepCandidates.materials.insert(key);
    for (const auto& [key, mesh] : meshes) sweepCandidates.meshes.insert(key);
    for (const auto& [key, mesh] : skinnedMeshes) sweepCandidates.skinnedMeshes.insert(key);
    for (const auto& [key, texture] : textures) sweepCandidates.textures.insert(key);
    assets.beginGeneration();
}

void Renderer::Impl::sweepStep() {
    if (!sweepArmed) return;
    if (++sweepFrames < kSweepAfterFrames) return;

    sweepArmed = false;
    sweepRun();
}

void Renderer::Impl::sweepRun() {
    // What the draws and the emitters hold by pointer
    std::unordered_set<const GpuMaterial*> usedMaterials;
    std::unordered_set<const GpuMesh*> usedMeshes;
    auto note = [&](const DrawItem& item) {
        usedMaterials.insert(item.material);
        usedMeshes.insert(item.mesh);
    };

    auto noteAll = [&](const std::vector<DrawItem>& items) {
        for (const DrawItem& item : items) note(item);
    };

    noteAll(opaque);
    noteAll(mask);
    noteAll(decals);
    noteAll(blend);
    noteAll(skies);
    noteAll(sfxOpaque);
    noteAll(refractionItems);
    noteAll(ldrBloomItems);
    noteAll(postProcessMaskItems);
    noteAll(shadowSolid);
    noteAll(shadowMasked);
    noteAll(smogItems);
    for (const SfxCaster& caster : shadowSfx) note(caster.item);

    // (the last frame's run-time items, which collectVisualItems makes again every frame)
    noteAll(itemOpaque);
    noteAll(itemMask);
    noteAll(itemBlend);
    noteAll(itemSfxOpaque);
    noteAll(itemDecals);
    noteAll(itemShadowSolid);
    noteAll(itemShadowMasked);
    noteAll(itemPostProcessMask);
    auto noteEmitters = [&](const std::unordered_map<const LyN::Particles::Emitter*, EmitterGpu>& emitters) {
        for (const auto& [emitter, gpu] : emitters) {
            for (const GpuMaterial* material : gpu.layers) usedMaterials.insert(material);
            for (const GpuMaterial* material : gpu.refractionLayers) usedMaterials.insert(material);
            for (const auto& items : gpu.meshItems) noteAll(items);
        }
    };

    noteEmitters(emitterGpu);
    noteEmitters(runtimeEmitterGpu);

    size_t materialsDropped = 0, meshesDropped = 0, skinnedDropped = 0, texturesDropped = 0;
    for (u64 key : sweepCandidates.materials) {
        const auto it = materials.find(key);
        if (it == materials.end() || usedMaterials.count(&it->second) || it->second.sfx) continue;

        materials.erase(it);
        materialsDropped++;
    }

    for (u32 key : sweepCandidates.meshes) {
        const auto it = meshes.find(key);
        if (it == meshes.end() || usedMeshes.count(&it->second)) continue;

        meshes.erase(it);
        meshesDropped++;
    }

    for (u32 key : sweepCandidates.skinnedMeshes) {
        const auto it = skinnedMeshes.find(key);
        if (it == skinnedMeshes.end() || usedMeshes.count(&it->second)) continue;

        skinnedMeshes.erase(it);
        skinnedDropped++;
    }

    for (u32 key : sweepCandidates.textures) {
        const auto it = textures.find(key);
        if (it == textures.end()) continue;

        // Only the cache holds it: no material, light, flare or draw has its id
        if (it->second && CFGetRetainCount((__bridge CFTypeRef)it->second) > kRetainCountOfCacheOnly) continue;

        textures.erase(it);
        texturesDropped++;
    }

    sweepCandidates = {};
    const size_t assetsDropped = assets ? assets->dropUnused() : 0;
    if (Gear::traceOn(Gear::Channel::LoadProfile))
        Gear::traceWrite(
            Gear::Channel::LoadProfile,
            "ZD_LOAD_PROFILE renderer sweep: %zu materials, %zu meshes, %zu skinned meshes, %zu textures and %zu "
            "cached files let go; %zu materials, %zu meshes, %zu textures left\n",
            materialsDropped, meshesDropped, skinnedDropped, texturesDropped, assetsDropped, materials.size(),
            meshes.size(), textures.size());
}

}  // namespace Host::Render
