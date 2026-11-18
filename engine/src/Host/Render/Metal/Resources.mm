#include <CoreFoundation/CoreFoundation.h>

#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/DebugSwitches.h"

// Resources (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   resources.mm                       (no class of its own)
//   resource_sweep.mm                  (no class of its own)

namespace Host::Render {

// Uploads: textures, meshes and materials (the layers' GPU forms: BasicRabbids, SplashRabbids,
// K3D_material_Refraction, SkyMat, CrackDirt).
namespace {

MTLPixelFormat metalFormat(LyN::K3D::PixelFormat f) {
    switch (f) {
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
MTLPixelFormat srgbFormat(MTLPixelFormat f) {
    switch (f) {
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
            return f;  // BC4 / BC5 have no sRGB form
    }
}

}  // namespace

id<MTLTexture> Renderer::Impl::uploadTexture(const LyN::K3D::TextureData& t, bool srgb) {
    const auto& base = t.levels[0];
    if (LyN::K3D::isBlockCompressed(t.format) && (base.width % 4 || base.height % 4)) return nil;
    const MTLPixelFormat format = srgb ? srgbFormat(metalFormat(t.format)) : metalFormat(t.format);
    MTLTextureDescriptor* d = t.faces == 6 ? [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:format
                                                                                                   size:base.width
                                                                                              mipmapped:NO]
                                           : [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                                width:base.width
                                                                                               height:base.height
                                                                                            mipmapped:NO];

    d.mipmapLevelCount = t.mips;
    d.usage = MTLTextureUsageShaderRead;
    if (t.format == LyN::K3D::PixelFormat::L8 || t.format == LyN::K3D::PixelFormat::BC4) {
        d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                  MTLTextureSwizzleOne);
    } else if (t.format == LyN::K3D::PixelFormat::A8L8) {
        d.swizzle = MTLTextureSwizzleChannelsMake(MTLTextureSwizzleRed, MTLTextureSwizzleRed, MTLTextureSwizzleRed,
                                                  MTLTextureSwizzleGreen);
    }

    id<MTLTexture> tex = [device newTextureWithDescriptor:d];
    for (size_t i = 0; i < t.levels.size(); i++) {
        const auto& l = t.levels[i];
        NSUInteger rowBytes = LyN::K3D::isBlockCompressed(t.format)
                                  ? NSUInteger(std::max(1u, (l.width + 3) / 4)) * LyN::K3D::blockBytes(t.format)
                                  : NSUInteger(l.width) * LyN::K3D::bytesPerPixel(t.format);

        [tex replaceRegion:MTLRegionMake2D(0, 0, l.width, l.height)
               mipmapLevel:i % t.mips
                     slice:i / t.mips
                 withBytes:l.pixels.data()
               bytesPerRow:rowBytes
             bytesPerImage:0];
    }

    return tex;
}

id<MTLTexture> Renderer::Impl::texture(u32 texKey, LyN::K3D::Assets& assets) {
    auto it = textures.find(texKey);
    if (it == textures.end()) {
        id<MTLTexture> tex = nil;

        // D3DSAMP_SRGBTEXTURE comes from the GPU texture's flags & ((device+0x256C & 0x80 | 0x40) << 22)
        // (0x5A9630). 0x54E170 gives .tex flag 0x2 (lightmaps and RNM maps only) GPU flag 0x10000000
        // and .tex flag 0x100000 (colour maps) 0x20000000. Device flag 0x80 (the gamma-correct
        // pipeline) is never set on PC, so only lightmaps are decoded; colour maps are sampled as
        // stored (see lighting.md, Gamma).
        if (auto t = assets.texture(texKey)) {
            if (t->desc.videoKey) {
                VideoTexture video;
                video.player = std::make_unique<LyN::Bink::Player>(assets.library(), t->desc.videoKey);
                if (const LyN::Bink::Frame* frame = video.player->frame()) {
                    MTLTextureDescriptor* d =
                        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                           width:frame->width
                                                                          height:frame->height
                                                                       mipmapped:NO];

                    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                    video.rgb = [device newTextureWithDescriptor:d];
                    uploadVideoPlanes(video, frame);
                    video.dirty = true;
                    tex = video.rgb;
                    videoTextures.emplace(texKey, std::move(video));
                }
            } else if (!t->data.levels.empty()) {
                const bool srgb = (t->desc.flags & 0x2) || (srgbAllGammaTextures && (t->desc.flags & 0x100000));

                // The pixels go to the GPU and the CPU's copy is let go: nothing reads them again but another
                // upload of this texture (rawTexture), which reads the file again (Assets::texturePixels)
                if (auto full = assets.texturePixels(texKey)) tex = uploadTexture(full->data, srgb);
                assets.releaseTexturePixels(texKey);
            }
        }

        it = textures.emplace(texKey, tex).first;
    }

    return it->second;
}

// The sampler state of a texture's own address modes (0x54D430 builds it from the .tex's bytes +0x4E and +0x4F
// through 0x54D970: 0 clamp, 1 wrap, 2 mirror, 3 mirror once, 4 border). nil for the engine's default sampler
// (wrap on both axes, the 25,475 textures that say so) and for cube maps (the exe's builder sets both to clamp
// for them; they are read by direction). Only the .tex's modes are taken: the filter bytes still aren't
// (deviations.md T310). Border (4) takes transparent black [I]: no shipped texture has it.
id<MTLSamplerState> Renderer::Impl::textureSampler(u32 texKey, LyN::K3D::Assets& assets) {
    if (!texKey) return nil;
    auto t = assets.texture(texKey);
    if (!t || t->data.faces == 6) return nil;
    const u8 u = t->desc.addressU, v = t->desc.addressV;
    if (u == 1 && v == 1) return nil;
    const u32 key = u32(u) << 8 | v;
    auto it = addressSamplers.find(key);

    if (it == addressSamplers.end()) {
        auto mode = [](u8 m) {
            switch (m) {
                case 0:
                    return MTLSamplerAddressModeClampToEdge;
                case 2:
                    return MTLSamplerAddressModeMirrorRepeat;
                case 3:
                    return MTLSamplerAddressModeMirrorClampToEdge;
                case 4:
                    return MTLSamplerAddressModeClampToBorderColor;
                default:
                    return MTLSamplerAddressModeRepeat;
            }
        };

        MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
        sd.minFilter = MTLSamplerMinMagFilterLinear;
        sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = mode(u);
        sd.tAddressMode = mode(v);
        sd.borderColor = MTLSamplerBorderColorTransparentBlack;
        sd.maxAnisotropy = 8;
        it = addressSamplers.emplace(key, [device newSamplerStateWithDescriptor:sd]).first;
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
bool Renderer::Impl::neverInSceneColour(const LyN::K3D::MaterialLayer& l) {
    const std::string& c = l.className;
    if (c == "CastShadowOnly" || c == "PostProcessMask" || c == "LDRBloom") return true;
    if (c == "SimpleSprite" || c == "PixelLitTransparency") return true;
    return !l.classDecoded && (c == "Refraction" || c == "SmogRabbids");
}

// The layers of a material that draw: every active layer, each its own draw (the layer
// loop 0x5A6EA0 skips layers whose draw flag 0x4D3DE0 cleared, i.e. inactive ones). Every class of the
// shipped data is decoded (OT-0144; the one name the exe has no class for ends the material's layers,
// k3d::Material::unregisteredClass), so the white opaque stand-in for an undecoded base layer is only for a
// class the loader couldn't read. -1 = the fallback material (no .mta).
std::vector<int> Renderer::Impl::drawnLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> out;
    auto m = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!m || m->layers.empty()) {
        out.push_back(-1);
        return out;
    }

    for (size_t i = 0; i < m->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& l = m->layers[i];
        if (l.inactive) continue;
        if (neverInSceneColour(l)) continue;
        if (!l.classDecoded && i != 0) continue;
        if (l.isClass("Refraction")) continue;  // the perturbation texture only (refractionLayers)
        out.push_back(int(i));
        if (firstLayerOnly) break;
    }

    return out;
}

// The layers of a material in the refraction list: the active K3D_material_Refraction layers
// with a distortion map (their pass mask, 0x4F4FB0, has 0x10 only then: 0x4F48D0 clears
// +0x108 without a map).
std::vector<const GpuMaterial*> Renderer::Impl::refractionLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<const GpuMaterial*> out;
    auto m = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!m) return out;
    for (size_t i = 0; i < m->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& l = m->layers[i];
        if (l.inactive || !l.isClass("Refraction")) continue;
        const GpuMaterial* g = gpuMaterial(mtaKey, int(i), assets);
        if (g->refraction) out.push_back(g);
    }

    return out;
}

// The layers of a material in the LDR bloom list: its active K3D_material_LDRBloom layers (pass mask 0x100000,
// 0x4F1830, the view's list +0x12D0).
std::vector<const GpuMaterial*> Renderer::Impl::ldrBloomLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<const GpuMaterial*> out;
    auto m = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!m) return out;
    for (size_t i = 0; i < m->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& l = m->layers[i];
        if (l.inactive || !l.isClass("LDRBloom")) continue;
        out.push_back(gpuMaterial(mtaKey, int(i), assets));
    }

    return out;
}

// The layers of a material in the post-process mask list: its active K3D_material_PostProcessMask layers (pass mask
// 0x80000, set by its constructor 0x4F3BC0 and kept by 0x4F4280 while its enable +0x180 is set, the class's default;
// the view's list +0x12E4). The layer indices, drawn with gpuMaterial into the mask texture (PostProcessing.mm).
std::vector<int> Renderer::Impl::postProcessMaskLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> out;
    auto m = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!m) return out;
    for (size_t i = 0; i < m->layers.size(); i++) {
        const LyN::K3D::MaterialLayer& l = m->layers[i];
        if (!l.inactive && l.isClass("PostProcessMask") && l.postProcessMask.enabled) out.push_back(int(i));
    }

    return out;
}

// The layers of a material in the spot shadow maps only: its active K3D_material_CastShadowOnly layers (pass
// mask 2, 0x4FB020). The layer indices, drawn with gpuMaterial into the shadow lists (scene.mm, visual_items.mm).
std::vector<int> Renderer::Impl::castShadowOnlyLayers(u32 mtaKey, LyN::K3D::Assets& assets) {
    std::vector<int> out;
    auto m = mtaKey ? assets.material(mtaKey) : nullptr;
    if (!m) return out;
    for (size_t i = 0; i < m->layers.size(); i++)
        if (!m->layers[i].inactive && m->layers[i].isClass("CastShadowOnly")) out.push_back(int(i));

    return out;
}

const GpuMaterial* Renderer::Impl::gpuMaterial(u32 mtaKey, int layerIndex, LyN::K3D::Assets& assets) {
    if (!mtaKey || layerIndex < 0) return &fallbackMaterial;
    const u64 cacheKey = (u64(u32(layerIndex)) << 32) | mtaKey;
    if (auto it = materials.find(cacheKey); it != materials.end()) return &it->second;
    GpuMaterial gm = fallbackMaterial;
    auto m = assets.material(mtaKey);
    if (m && size_t(layerIndex) < m->layers.size()) {
        const LyN::K3D::MaterialLayer& layer = m->layers[layerIndex];
        gm.alpha = layer.alpha;
        if (const LyN::K3D::MaterialLayer* b = layer.isClass("BasicRabbids") ? &layer : nullptr) {
            gm.alphaThreshold = b->alphaThreshold;
            if (b->blendMode >= 1 && b->blendMode <= 4) gm.blendMode = b->blendMode;
            namespace F = LyN::K3D::BasicRabbidsFlags;
            gm.forwardFlags =
                b->classFlags & (F::kSmog | F::kFog | F::kDiffuseLighting | F::kSpecularLighting | F::kBoxEnv);
            b->diffuseMultiplier(gm.diffuseMultiplier);
            gm.rimParams[0] = b->rimPower();
            gm.rimParams[1] = b->rimMul();
            gm.rimParams[2] = b->rim[2];
            gm.rimParams[3] = b->specCubeIntensity();
            gm.features[2] = (b->classFlags & LyN::K3D::BasicRabbidsFlags::kRim) ? 1 : 0;

            // key builder 0x4FFDC0: USE_INSTANCECOLOR2 wins over USE_INSTANCECOLOR
            if (b->classFlags & LyN::K3D::BasicRabbidsFlags::kInstanceColor2) {
                gm.features2[0] = 4;
            } else if (b->classFlags & LyN::K3D::BasicRabbidsFlags::kInstanceColor) {
                gm.features2[0] = 2;
            }

            if (u32 key = b->normalMapKey()) {  // the G-buffer drops it with ZD_PC_NORMALS (drawItem)
                if (auto t = assets.texture(key)) {
                    gm.normalMap = texture(key, assets);

                    // USE_NORMALMAP_BC5 when the map is BC5 (key builder 0x4FFDC0)
                    if (gm.normalMap) gm.features[3] = t->data.format == LyN::K3D::PixelFormat::BC5 ? 2 : 1;
                }
            }

            if (u32 key = b->rgbaoKey()) {
                gm.rgbao = texture(key, assets);
                if (gm.rgbao) {
                    gm.features[0] = b->rgbaoMode;
                    gm.features[1] = (b->classFlags & LyN::K3D::BasicRabbidsFlags::kUv2Details) ? 1 : 0;
                }
            }

            if (u32 texKey = b->uv1ParamsKey()) gm.uv1Params = texture(texKey, assets);
        }

        if (layer.isClass("BasicOpaque")) {
            gm.basicOpaque = true;
            gm.basicXyzMapping = layer.basicOpaque.xyzMapping != 0;
            gm.basicUv = layer.basicOpaque.uv[0];
            std::copy(std::begin(layer.basicOpaque.color), std::end(layer.basicOpaque.color), gm.diffuseMultiplier);
            std::copy(std::begin(layer.basicOpaque.lightParams), std::end(layer.basicOpaque.lightParams),
                      gm.basicLightParams);
            std::copy(std::begin(gm.basicLightParams), std::end(gm.basicLightParams), gm.rimParams);
        } else if (layer.isClass("VertexLitTransparency")) {
            gm.vertexTransparency = true;
            gm.vertexNoLighting = layer.vertexTransparency.noLighting != 0;
            gm.alpha = LyN::K3D::AlphaMode::Blend;
            gm.blendMode = 1;  // shipped bus windows and trail: alpha blend (0x4F6930 / 0x4AB7F0)
            std::copy(std::begin(layer.vertexTransparency.color), std::end(layer.vertexTransparency.color),
                      gm.diffuseMultiplier);
            std::copy(std::begin(layer.vertexTransparency.selfIllum), std::end(layer.vertexTransparency.selfIllum),
                      gm.vertexSelfIllum);
        } else if (layer.isClass("SelfIllum")) {
            gm.selfIllum = true;
            gm.alpha = LyN::K3D::AlphaMode::Blend;  // tech_RenderSelfIllum draws directly into the scene target
            std::copy(std::begin(layer.selfIllum.diffuseColor), std::end(layer.selfIllum.diffuseColor),
                      gm.selfIllumColor);
            for (int c = 0; c < 4; c++) {
                gm.diffuseMultiplier[c] = gm.selfIllumColor[c];
                gm.selfIllumMaskColor[c] =
                    layer.selfIllum.maskColor[c] * layer.selfIllum.maskIntensity * layer.selfIllum.colorMultiplier;
            }

            gm.diffuseMultiplier[3] *= layer.selfIllum.intensity;  // 0x4F5821: +0x58 scales alpha only
            gm.selfIllumThreshold = layer.selfIllum.opacityThreshold;
            gm.selfIllumOpacityMask = layer.selfIllum.opacityMask && !layer.selfIllum.field5C && layer.slotKey(0) &&
                                      layer.selfIllum.blendState == 0x1B;
            gm.selfIllumMask = layer.slotKey(1) != 0;  // 0x4F57DE: +0x88, not +0x7C
            if (gm.selfIllumMask && layer.slotKey(1)) gm.selfIllumMaskTexture = texture(layer.slotKey(1), assets);
        }

        if (layer.isClass("SmogRabbids")) {
            gm.smog = true;
            gm.smogMode = layer.smog.mode;
            gm.smogNoise[0] = layer.smog.noiseScale;
            gm.smogNoise[1] = layer.smog.noiseSpeed;
            gm.smogNoise[2] = layer.smog.noiseIntensity;
        }

        if (layer.isClass("CrackDirt") && layer.classVersion >= 7) {
            setupDecal(gm, layer, assets);
        } else if (layer.isClass("SkyMat")) {
            setupSky(gm, layer, assets);
        } else if (layer.isClass("SplashRabbids")) {
            setupSfx(gm, layer, assets);
        } else if (layer.isClass("Refraction")) {
            setupRefraction(gm, layer, assets);
        } else if (layer.isClass("Projector")) {
            setupProjector(gm, layer, assets);
        } else if (layer.isClass("LDRBloom")) {
            setupLdrBloom(gm, layer, assets);
        } else if (layer.isClass("PostProcessMask")) {
            setupPostProcessMask(gm, layer, assets);
        } else if (!layer.textureSlots.empty() && layer.textureSlots[0]) {
            if (id<MTLTexture> tex = texture(layer.textureSlots[0], assets)) {
                gm.diffuse = tex;
                gm.diffuseSampler = textureSampler(layer.textureSlots[0], assets);
            }
        }

        // The layer's spot shadow mask (the class's +0x34, read by 0x4D3DE0): an alpha-tested
        // layer's diffuse (0x4FF6A0, 0x500D50), which the shadow pass tests with USE_MASK
        if (layer.isClass("BasicRabbids") || layer.isClass("SplashRabbids")) {
            const u32 flags = layer.isClass("SplashRabbids") ? layer.splash.flags : layer.classFlags;
            gm.shadowMask = (flags & 0x40) && layer.slotKey(0) != 0;
        } else if (layer.isClass("CastShadowOnly")) {
            // The class's vt+0x34 (0x4FADE0, read by 0x4D3DE0 -> 0x4D3F80): the texture (+0x54) is the shadow pass's mask
            // only when the flags (+0x50) are exactly 1 (the enable +0x58 isn't read), with the threshold 0.5, the mask
            // scale 1 and no UV transform; otherwise the shadow draw is solid (0x5A8A00: shadowMap.fx tech_ShadowMapDB
            // without USE_MASK). The shipped layer has no texture and flags 0
            gm.shadowMask = layer.castShadowOnly.flags == 1 && layer.slotKey(0) != 0;
            gm.alphaThreshold = 0.5f;
        }
    }

    return &materials.emplace(cacheKey, gm).first->second;
}

// 0x502560: a curve as 3 x float4 for ComputeCurve: its first five samples (the last one
// repeated) as four linear segments. x is the sample's own 0..1 position, y is scaled to the
// curve's range; without a curve, the value at x = 0, 0.25, 0.5, 0.75, 1.
void Renderer::Impl::curveTable(const LyN::K3D::Curve* c, f32 value, f32 out[3][4]) {
    f32 x[5] = {0, 0.25f, 0.5f, 0.75f, 1}, y[5] = {value, value, value, value, value};
    if (c && !c->samples.empty()) {
        for (size_t i = 0; i < 5; i++) {
            const LyN::K3D::Curve::Sample& s = c->samples[std::min(i, c->samples.size() - 1)];
            x[i] = s.x;
            y[i] = s.y * (c->maxY - c->minY) + c->minY;
        }
    }

    for (int k = 0; k < 4; k++) {
        const f32 dx = x[k + 1] - x[k];
        const f32 slope = std::fabs(dx) > 1e-7f ? (y[k + 1] - y[k]) / dx : 0.0f;
        out[0][k] = slope;
        out[1][k] = y[k] - x[k] * slope;
    }

    out[2][0] = x[1], out[2][1] = x[2], out[2][2] = x[3], out[2][3] = 0;
}

// SplashRabbids: the textures, defines and constants of its compile step (0x5017C0) and key
// builder (0x503250).
void Renderer::Impl::setupSfx(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    auto sm = std::make_shared<SfxMaterial>();
    SfxMaterial& m = *sm;
    const LyN::K3D::SplashParams& p = m.p = l.splash;

    m.frozen = l.inactive;
    const u32 flags = p.flags, blend = p.blendMode;
    namespace F = LyN::K3D::SplashFlags;
    m.lit = (flags & (F::kDiffuseLighting | F::kSpecularLighting)) != 0;
    m.refraction = (blend == 1 || blend == 3) && p.refractionIntensity > 0 && l.slotKey(3);
    m.onlyRefract = m.refraction && p.onlyRefract;
    u32& f = m.features;

    // Textures: the diffuse only when enabled (else the default white); the normal map when
    // enabled and lit, or for the G-buffer; the refraction layer 2 whenever it has a key.
    m.diffuse = white;
    if (u32 key = l.slotKey(0)) {
        if (id<MTLTexture> t = texture(key, assets)) {
            m.diffuse = t;
            m.diffuseSampler = textureSampler(key, assets);
        }
    }

    m.normal = m.encoded = m.refract1 = m.refract2 = white;
    if (u32 key = l.slotKey(1); key && (m.lit || blend == 0)) {
        if (auto t = assets.texture(key)) {
            if (id<MTLTexture> tex = texture(key, assets)) {
                m.normal = tex;
                f |= Sfx::kBump;
                if (t->data.format == LyN::K3D::PixelFormat::BC5) f |= Sfx::kBc5;  // format byte 32
            }
        }
    }

    if (u32 key = l.slotKey(2)) {
        if (id<MTLTexture> t = texture(key, assets)) {
            m.encoded = t;
            f |= Sfx::kEncoded;
        }
    }

    if (m.refraction) {
        if (id<MTLTexture> t = texture(l.textureSlots[3], assets)) m.refract1 = t;
        f |= Sfx::kRefraction1;
        if (l.textureSlots[4]) {  // its enable flag is ignored (0x5017C0: +0xD8 != 0)
            if (id<MTLTexture> t = texture(l.textureSlots[4], assets)) m.refract2 = t;
            f |= Sfx::kRefraction2;
        }

        if (blend == 3) f |= Sfx::kRefractionAddAlpha;
        if (p.refractionMask) f |= Sfx::kRefractionMask;
    }

    // Defines
    if (flags & F::kAnimatedTexture) {
        f |= Sfx::kAnimatedTexture;
        if (flags & F::kAnimatedBlend) f |= Sfx::kAnimatedBlend;
        if (p.animLines != 1.0f) f |= Sfx::kAnimatedLines;
    }

    if (flags & F::kParticleTime) f |= Sfx::kParticleTime;

    // USE_UV_TRANSFORM: the draw's UV block has a mapper with modifiers (or planar), 0x5A5190
    if (p.uv[0].transforms() || (m.refraction && (p.uv[1].transforms() || (l.textureSlots[4] && p.uv[2].transforms()))))
        f |= Sfx::kUvTransform;

    // USE_PLANAR1 / USE_PLANAR2 (0x5A49D0 from 0x5A57C0's per-mapper flags): mapper 0, and
    // mapper 1 (the refraction layers; mapper 2 has no define and follows mapper 1's). The
    // identity and world gizmos are projected (UvMapper::planarProjected; the world one per
    // draw in sfxUniforms), the unshipped others would stay on the mesh UVs.
    if (p.uv[0].planarProjected()) f |= Sfx::kPlanar1;
    if (m.refraction && p.uv[1].planarProjected()) f |= Sfx::kPlanar2;
    if (flags & F::kAlphaTest) f |= Sfx::kAlphaTest;
    if (flags & F::kNoVertexRgb) f |= Sfx::kNoVertexRgb;
    if (p.spriteLighting == 1 || p.spriteLighting == 2) f |= Sfx::kSpriteHalfNormal;
    if (p.spriteLighting == 2) f |= Sfx::kSpriteNoNormal;
    if (p.noiseIntensity[0] != 0) f |= Sfx::kNoiseX;
    if (p.noiseIntensity[1] != 0) f |= Sfx::kNoiseY;
    if (p.noiseIntensity[2] != 0) f |= Sfx::kNoiseZ;
    if (p.uv2Details) f |= Sfx::kUv2Details;
    if (flags & F::kNearFade) f |= Sfx::kNearFade;
    if (flags & F::kAngularFade) f |= Sfx::kAngularFade;
    if (blend != 0) {  // tech_Forward only
        if (flags & F::kDiffuseLighting) f |= Sfx::kDiffuseLighting;
        if (flags & F::kSpecularLighting) f |= Sfx::kSpecularLighting;
        if ((flags & F::kBoxEnv) && (flags & F::kSpecularLighting)) f |= Sfx::kBoxEnv;
        if (flags & F::kLightingToAlpha) f |= Sfx::kLightingToAlpha;
        if (flags & F::kInstanceColor) f |= Sfx::kInstanceColor;
        if (flags & F::kDepthTransparency) f |= Sfx::kDepthTransparency;
    }

    if (m.onlyRefract)  // tech_OnlyRefract strips the lighting, bump and encoded defines
        f &= ~(Sfx::kDiffuseLighting | Sfx::kSpecularLighting | Sfx::kBump | Sfx::kEncoded | Sfx::kBoxEnv);

    // VS_MatConst
    const f32 cols = p.animColumns, lines = p.animLines;
    m.anim[0] = cols * lines, m.anim[1] = 1.0f / cols;
    m.anim[2] = (flags & F::kClockPeriod) ? p.period : 256.0f, m.anim[3] = p.animSpeed;
    m.animLines[0] = lines, m.animLines[1] = 1.0f / lines, m.animLines[2] = 1.0f / (cols * lines);
    for (int k = 0; k < 3; k++) {
        m.noiseSpeed[k] = p.noiseSpeed[k];
        m.noiseIntensity[k] = p.noiseIntensity[k];
        m.noiseScale[k] = p.noiseScale[k] * 0.15915494f;  // 1 / 2 pi
    }

    m.noiseIntensity[3] = (flags & F::kNoisePositive) ? 0.0f : -100000.0f;
    m.noiseScale[3] = (flags & F::kNoiseVertexRed) ? 1.0f : 0.0f;
    m.fades[0] = 1.0f / p.nearFade;
    m.fades[1] = -std::max(p.angularFade, 1.0f);
    for (int k = 0; k < 4; k++)
        if (p.curves[k].key) m.curves[k] = assets.curve(p.curves[k].key);
    if (flags & F::kParticleTime) {
        for (int k = 0; k < 4; k++) curveTable(m.curves[k].get(), p.curves[k].value, &m.curveTables[3 * k]);
    }

    // PS_MatConst
    m.params[0][0] = p.specIntensity * (blend != 0 ? 4.0f : 1.0f);
    m.params[0][1] = p.specPower * (blend == 0 ? 0.01f : 1.0f);
    m.params[0][2] = p.cubeBlur;
    m.params[0][3] = p.cubeIntensity * 0.25f;
    m.params[1][0] = 1.0f / cols, m.params[1][1] = -1.0f;
    m.params[1][2] = p.selfIllum, m.params[1][3] = p.depthFactor;
    std::copy(l.slotParams[0].color, l.slotParams[0].color + 4, m.color);
    m.refractParam[0] = l.slotParams[4].color[3];
    m.refractParam[1] = p.refractionIntensity;

    updateSfx(m, 0);
    gm.sfx = sm;
    gm.alpha = l.alpha;
    sfxMaterials.push_back(sm);
}

// 0x503580, once per frame: the material clock (+0x50), wrapped at 256 s or the period,
// and f4_Curves from the curves at that clock. With USE_PARTICLE_TIME f4_Curves is zero (the
// shader evaluates the curves per vertex). The UV matrices come from the UV clock.
void Renderer::Impl::updateSfx(SfxMaterial& m, f32 dt) {
    namespace F = LyN::K3D::SplashFlags;
    const LyN::K3D::SplashParams& p = m.p;
    if (p.flags & F::kParticleTime) {
        std::fill(m.curvesNow, m.curvesNow + 4, 0.0f);
    } else {
        if (!m.frozen) {
            if (p.flags & F::kClockRuns) m.clock += dt;
            const f32 wrap = (p.flags & F::kClockPeriod) ? p.period : 256.0f;
            if (wrap > 0)
                while (m.clock > wrap) m.clock -= wrap;
        }

        for (int k = 0; k < 4; k++) {
            if (m.curves[k]) {
                m.curvesNow[k] = m.curves[k]->evaluate(m.clock);
            } else {
                m.curvesNow[k] = k < 2 ? p.curves[k].value : p.curves[k].value * m.clock;
            }
        }
    }

    for (int i = 0; i < 3; i++) LyN::K3D::uvMatrix(p.uv[i], uvClock, m.uvMat[i]);
}

// K3D_material_Refraction's draw setup (0x4F48D0): no draw without a distortion map (+0x100,
// enabled by +0x108). The mask goes on sampler 1 when it's set and enabled (+0x10C) and not
// read from the distortion map's alpha, else Internal/White (view+0x5C, 0x4818C0: 2x2, bytes
// 0xFF). USE_DISTO_ALPHA_CHANNEL_MASK when +0x110 is set or the mask is the distortion map
// itself with no UV modifier on either mapper, and the map is A8R8G8B8 or DXT5 (format 0 or
// 0xB); no shipped layer has it. USE_UV_TRANSFORM when either mapper transforms (0x4F4850,
// 0x5A5190); USE_ANIMATED_TEXTURE / _BLEND from +0x124.
void Renderer::Impl::setupRefraction(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    const LyN::K3D::MaterialLayer::Refraction& f = l.refraction;
    auto bumpTex = l.slotKey(0) ? assets.texture(l.textureSlots[0]) : nullptr;
    id<MTLTexture> bump = bumpTex ? texture(l.textureSlots[0], assets) : nil;

    if (!bump) return;
    auto r = std::make_shared<RefractionMaterial>();
    r->bump = bump;
    r->mask = white;
    const bool sameMap = l.slotKey(1) && l.textureSlots[1] == l.textureSlots[0] && f.uv[0].modifiers.empty() &&
                         f.uv[1].modifiers.empty();
    const LyN::K3D::PixelFormat fmt = bumpTex->data.format;
    const bool alphaMask =
        (f.alphaMask || sameMap) && (fmt == LyN::K3D::PixelFormat::A8R8G8B8 || fmt == LyN::K3D::PixelFormat::DXT5);

    if (alphaMask) {
        r->features |= Refr::kAlphaMask;
    } else if (u32 key = l.slotKey(1)) {
        if (id<MTLTexture> t = texture(key, assets)) r->mask = t;
    }

    if (f.uv[0].transforms() || f.uv[1].transforms()) r->features |= Refr::kUvTransform;
    if (f.animFlags & 1) {
        r->features |= Refr::kAnimatedTexture;
        if (f.animFlags & 2) r->features |= Refr::kAnimatedBlend;
    }

    r->intensity = f.intensity;
    r->columns = f.animColumns;
    r->speed = f.animSpeed;
    r->uv[0] = f.uv[0];
    r->uv[1] = f.uv[1];

    // refraction_3DPass.metal takes the mesh UVs: the PC cache has no variant with USE_PLANAR1/2,
    // and no shipped Refraction mapper is planar with a gizmo the engine projects (refract.mta's
    // has gizmo 2), so uvMatrix must not return a planar mapper's position rows here.
    for (LyN::K3D::UvMapper& m : r->uv)
        if (m.planarProjected()) m.type = 0;
    gm.refraction = std::move(r);
}

// SkyMat: the shader key (0x4D6C20) and PS_ElemConst (0x4D6740). There's no sun light in
// what the engine draws, so the sun direction is the default (0, 0, 1).
void Renderer::Impl::setupSky(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    const LyN::K3D::MaterialLayer::Sky& s = l.sky;
    gm.sky = true;
    auto set = [&](int reg, f32 x, f32 y, f32 z, f32 w) {
        gm.skyConst[reg][0] = x, gm.skyConst[reg][1] = y, gm.skyConst[reg][2] = z, gm.skyConst[reg][3] = w;
    };

    auto setColor = [&](int reg, const f32 c[4]) { set(reg, c[0], c[1], c[2], c[3]); };
    setColor(0, s.colorUp);
    setColor(1, s.colorDown);
    const f32 range = s.slope[1] - s.slope[0];
    set(2, 1.0f / range, -s.slope[0] / range, 0, 0);
    set(3, 0, 0, 1, 0);
    set(4, s.sunColor[0], s.sunColor[1], s.sunColor[2], s.sunIntensity);
    set(5, s.haloColor[0], s.haloColor[1], s.haloColor[2], s.haloIntensity);
    set(6, s.sunPower, s.haloPower, 1.0f + 2.0f * s.sunHardness, -s.sunHardness);
    set(7, s.colorBack[0], s.colorBack[1], s.colorBack[2], s.backPower);
    for (int i = 0; i < 4; i++) {
        set(8 + 2 * i, 0, 0, s.layers[i].scale[0], s.layers[i].scale[1]);  // the scroll never advances
        setColor(9 + 2 * i, s.layers[i].color);
        if (s.textureEnable[i] && s.textures[i]) {
            gm.skyLayers[i] = texture(s.textures[i], assets);
            if (gm.skyLayers[i]) gm.skyFlags |= 1u << i;
        }
    }

    if (s.sunHaloEnable && s.sunIntensity > 0.001f) gm.skyFlags |= 0x10;
    if (s.sunHaloEnable && s.haloIntensity > 0.001f) gm.skyFlags |= 0x20;
    const bool back = std::fabs(s.colorBack[0] - 1) > 0.01f || std::fabs(s.colorBack[1] - 1) > 0.01f ||
                      std::fabs(s.colorBack[2] - 1) > 0.01f;
    if (back && s.backEnable) gm.skyFlags |= 0x40;
    if (Gear::switchGet("ZD_LOG_SKY"))
        LOG_INFO("sky material: flags %X, layer 0 texture %08X (%s)", gm.skyFlags, s.textures[0],
                 gm.skyLayers[0] ? "loaded" : "none");
}

// CrackDirt: the textures, key flags and constants its draw setup (0x4EFF50) picks.
void Renderer::Impl::setupDecal(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    const auto& cd = l.crackDirt;
    gm.decal = true;
    auto slotTexture = [&](int i) -> std::shared_ptr<const LyN::K3D::Assets::Texture> {
        if (!l.textureSlots[i] || !l.slotParams[i].enabled) return nullptr;
        return assets.texture(l.textureSlots[i]);
    };
    if (auto t = slotTexture(0)) {  // USE_DIFFUSE (+ DXT1_DIFFUSE)
        gm.diffuse = texture(l.textureSlots[0], assets);
        gm.diffuseSampler = textureSampler(l.textureSlots[0], assets);
        gm.decalTargets |= 1;
        gm.features2[1] |= 1;
        gm.features2[3] = t->data.format == LyN::K3D::PixelFormat::DXT1 ? 1 : 0;
    }

    if (slotTexture(2)) {  // USE_SPECULAR
        gm.uv1Params = texture(l.textureSlots[2], assets);
        gm.decalTargets |= 2;
        gm.features2[1] |= 2;
    }

    if (auto t = slotTexture(3)) {  // USE_BUMP (+ USE_NORMALMAP_BC5)
        gm.normalMap = texture(l.textureSlots[3], assets);
        gm.decalTargets |= 4;
        gm.features[3] = t->data.format == LyN::K3D::PixelFormat::BC5 ? 2 : 1;
    }

    l.diffuseMultiplier(gm.decalDiffuse);
    if ((gm.decalTargets & 2) && !(gm.decalTargets & 1)) gm.decalDiffuse[0] = gm.decalDiffuse[1] = 1;
    gm.decalSpecular[0] = -1;
    gm.decalSpecular[1] = cd.hardnessCenter - cd.hardnessWidth;
    gm.decalSpecular[2] = cd.hardnessCenter + cd.hardnessWidth;
    gm.decalSpecular[3] = cd.noiseScale;
    gm.decalAlpha[0] = cd.noiseOffset;
    gm.decalAlpha[1] = cd.noiseStrength;
    gm.decalAlpha[2] = -1;
    gm.decalAlpha[3] = cd.alpha;
    gm.fadeNear = cd.fadeNear;
    gm.fadeFar = cd.fadeFar;
    gm.uvScale[0] = cd.uvScale[0];
    gm.uvScale[1] = cd.uvScale[1];
    if (cd.blendMode == 5) gm.decalBlend = 1;
    if (cd.blendMode == 0xB) {
        gm.decalBlend = 2;
        gm.features2[2] = 1;  // UNBIAS_ALBEDO
    }
}

// A visual of an object the gamecode spawns (Scene::kitVisuals), prepared as collectVisualItems makes it the
// first time one shows (visual_items.mm): its mesh (the skinned vertices with their blend data for a skinned
// mesh, else the rigid mesh), then, as further steps of the prewarm, the materials of its parts' list. The
// mesh and the material steps are the ones that took 17 to 28 ms of a frame.
void Renderer::Impl::warmKitVisual(u32 viiKey, LyN::K3D::Assets& assets) {
    auto vi = assets.visualInstance(viiKey);
    if (!vi || !vi->visualKey) return;
    auto mesh = assets.mesh(vi->visualKey);
    if (!mesh || (!mesh->materialListKey && !vi->materialListKey)) return;
    const bool skinned = !mesh->skinned.vertices.empty();
    const LyN::K3D::RenderMesh& rm = skinned ? mesh->skinned : mesh->render;
    if (rm.vertices.empty()) return;
    if (skinned) {
        uploadSkinnedMesh(vi->visualKey, rm);
        sweepCandidates.skinnedMeshes.erase(vi->visualKey);
    } else {
        uploadMesh(vi->visualKey, *mesh);
        sweepKeepMesh(vi->visualKey);
    }

    const u32 listKey = vi->materialListKey ? vi->materialListKey : mesh->materialListKey;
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
        id<MTLTexture> tex = nil;
        if (assets.texture(texKey)) {
            if (auto full = assets.texturePixels(texKey)) tex = uploadTexture(full->data, false);
            assets.releaseTexturePixels(texKey);
        }

        it = rawTextures.emplace(texKey, tex).first;
    }

    return it->second;
}

const GpuMesh& Renderer::Impl::uploadMesh(u32 key, const LyN::K3D::Assets::Mesh& mesh) {
    auto [it, inserted] = meshes.try_emplace(key);
    GpuMesh& gm = it->second;
    if (inserted) {
        const auto& rm = mesh.render;
        gm.vertices = [device newBufferWithBytes:rm.vertices.data()
                                          length:rm.vertices.size() * sizeof(LyN::K3D::Vertex)
                                         options:MTLResourceStorageModeShared];
        gm.indices = [device newBufferWithBytes:rm.indices.data()
                                         length:rm.indices.size() * sizeof(u32)
                                        options:MTLResourceStorageModeShared];
        gm.parts = rm.parts;
    }

    return gm;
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
namespace {

constexpr u32 kSweepAfterFrames = 90;  // 1.5 s of a state: what its first moments draw is in the lists

}  // namespace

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
    auto note = [&](const DrawItem& d) {
        usedMaterials.insert(d.material);
        usedMeshes.insert(d.mesh);
    };

    auto noteAll = [&](const std::vector<DrawItem>& items) {
        for (const DrawItem& d : items) note(d);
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
    for (const SfxCaster& c : shadowSfx) note(c.item);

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
            for (const GpuMaterial* m : gpu.layers) usedMaterials.insert(m);
            for (const GpuMaterial* m : gpu.refractionLayers) usedMaterials.insert(m);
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
        if (it->second && CFGetRetainCount((__bridge CFTypeRef)it->second) > 1) continue;
        textures.erase(it);
        texturesDropped++;
    }

    sweepCandidates = {};
    const size_t assetsDropped = assets ? assets->dropUnused() : 0;
    if (Gear::switchGet("ZD_LOAD_PROFILE"))
        LOG_INFO("ZD_LOAD_PROFILE renderer sweep: %zu materials, %zu meshes, %zu skinned meshes, %zu textures and %zu "
                 "cached files let go; %zu materials, %zu meshes, %zu textures left",
                 materialsDropped, meshesDropped, skinnedDropped, texturesDropped, assetsDropped, materials.size(),
                 meshes.size(), textures.size());
}

}  // namespace Host::Render
