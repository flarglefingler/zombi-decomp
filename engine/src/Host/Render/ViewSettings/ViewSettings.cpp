// The render settings of a view: where they come from and how they are combined.
//
// The settings come from two kinds of source: the world modifiers (global render-parameter blocks) and the
// render-parameter volumes (boxes in the world, weighted by where the camera stands in them). `resolveSettings`
// turns one block of the data into the renderer's `ViewSettings`; `setViewSettings` makes the list of sources of a
// scene; `settingsAt` gives the settings of the view being drawn: with a session, the render parameters' own choice of
// block per group and their timed cross-fades (`settingsFromFades`), without one, the static mix
// (`settingsFromSources`). `blendGroup` is one group's cross-fade (0x6A6940's per-group functions) and
// `compositeGroup` the volumes' composite of one group (0x6AC490).
//
// Docs: docs/formats/postprocess.md (Timed cross-fades, Per view), docs/deviations.md T165, T170, T352, T353, T357,
// docs/known-bugs.md 198.
#include "Render/Metal/RendererImpl.h"

#include <bit>
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// The effect mask of the settings (PostProcessSettings::effects): one bit per post effect.
constexpr u32 kEffectBloom = 0x1;
constexpr u32 kEffectAntiAliasing = 0x2;  // slot 1
constexpr u32 kEffectDof = 0x4;
constexpr u32 kEffectRefraction = 0x8;
constexpr u32 kEffectGrade = 0x10;  // colour remap + saturation
constexpr u32 kEffectNoise = 0x20;
constexpr u32 kEffectRemanence = 0x40;
constexpr u32 kEffectZoomBlur = 0x100;
constexpr u32 kEffectVignette = 0x4000;
constexpr u32 kEffectFullscreenColor = 0x8000;
constexpr u32 kEffectChromatic = 0x10000;

// The fog's flags (rs.fog.flags, +0xFC).
constexpr u32 kFogFlagOn = 0x1;
constexpr u32 kFogFlagSmog = 0x20;
constexpr u32 kFogFlagSmogDebug = 0x40000000;  // the debug flag: smog off

// The two switches a flags word means (the fog quad's 1, the smog pass's 0x20 without its debug flag)
void fogFlagsSet(ViewSettings::Fog& fog, u32 flags) {
    fog.flags = flags;
    fog.on = (flags & kFogFlagOn) != 0;
    fog.smog = (flags & kFogFlagSmog) && !(flags & kFogFlagSmogDebug);
}

// The parameter group that carries the viewports byte (group bit 0, 0x6AC490).
constexpr u32 kViewportsGroup = 0x1;
constexpr u8 kAllViewports = 0xFF;  // the composite's reset (0x48A7A0)
constexpr u32 kViewIndexMask = 7;  // a view's bit in the viewports byte: the index modulo 8

// Colours are bytes, R first, packed in a u32 (the settings' colour words) and floats in 0..1 here.
constexpr int kBitsPerChannel = 8;
constexpr u32 kChannelMask = 0xFF;
constexpr int kMaxChannelValue = 255;
constexpr f32 kByteScale = 255.0f;

// Counts of the arrays of a settings block.
constexpr int kRgbChannels = 3;
constexpr int kRgbaChannels = 4;
constexpr int kPrecompGroups = 4;  // the precomputed light's factors
constexpr int kBloomThresholdLanes = 4;
constexpr int kZoomBlurLanes = 4;
constexpr int kRemapCurveCount = 4;  // red, green, blue, then the master curve
constexpr int kMasterCurve = 3;
constexpr int kRemapLutSamples = 16;  // the grade's table: 16 samples per channel
constexpr f32 kRemapLutStep = 0.06666667f;  // 1 / 15: the curves' input range between two samples
constexpr f32 kRemapLastSample = 15.0f;  // the composite's 16-point curves are sampled at i / 15
constexpr int kBoxAxes = 3;
constexpr int kGroupSlots = 32;  // a slot per bit of the groups word (the engine's go from 0 to 29)

constexpr f32 kMinLuminance = 1e-3f;  // [I] the guard of the exposure's division
constexpr f32 kNeutralBloomRadius = 8;  // the neutral block's bloom radius (0x6A8AB0)
constexpr u8 kBlankBlockIndexByte = 0xAA;  // the index bytes of an all-zero DXT5 block

// ZD_FORCE_FULLSCREEN_COLOR "r,g,b,a[,mask default]" in 0..255: the values it starts from.
constexpr int kForcedFullscreenValues = 5;
constexpr f32 kForcedFullscreenAlpha = 174;  // [I] a debug default
constexpr f32 kForcedFullscreenMaskDefault = 255;  // [I] a debug default

// The groups the engine resolves, in the order 0x6A6940's blend loop walks them (bit 0 to 29)
const u32 kResolvedGroups[] = {Group::kColours,         Group::kFog,       Group::kAo,           Group::kCamera,
                               Group::kBloom,           Group::kDof,       Group::kRemanence,    Group::kZoomBlur,
                               Group::kGrade,           Group::kNoise,     Group::kAntiAliasing, Group::kVignette,
                               Group::kFullscreenColor, Group::kChromatic, Group::kRefraction,   Group::kBorder};

}  // namespace

// A DXT5 texture whose every block is zero: the PC build's LGT_vignette.PC.tdt.
bool Renderer::Impl::isBlank(const LyN::K3D::TextureData& textureData) {
    if (textureData.levels.empty()) return true;

    for (u8 byte : textureData.levels[0].pixels) {
        if (byte != 0 && byte != kBlankBlockIndexByte) return false;  // 0xAA: the index bytes of an all-zero block
    }

    return true;
}

ViewSettings Renderer::Impl::resolveSettings(const LyN::World::RenderSettings& renderSettings,
                                             LyN::K3D::Assets& assets) {
    ViewSettings settings;
    for (int i = 0; i < kRgbChannels; i++) {
        settings.ambient[i] = f32((renderSettings.ambient >> (kBitsPerChannel * i)) & kChannelMask) / kByteScale;
        settings.fillColor[i] = f32((renderSettings.color9C >> (kBitsPerChannel * i)) & kChannelMask) / kByteScale;
        settings.rimColor[i] = f32((renderSettings.rimColor >> (kBitsPerChannel * i)) & kChannelMask) / kByteScale;
    }

    settings.lightFactor = renderSettings.lightFactor;
    std::copy(renderSettings.precompGroups, renderSettings.precompGroups + kPrecompGroups, settings.precompGroups);
    settings.envIntensity = renderSettings.envIntensity;
    settings.ao = renderSettings.ao.enabled != 0;
    settings.aoContrast = renderSettings.ao.contrast;

    // ReadExposure: the adapted luminance is clamped to t_LuminanceControl.xy. Eye adaptation
    // isn't done, so the measured luminance is taken as 1 before the clamp.
    const f32* luminanceControl = renderSettings.hdr.luminanceControl;
    f32 adapted = std::clamp(1.0f, luminanceControl[0], std::max(luminanceControl[0], luminanceControl[1]));
    settings.exposure = kMiddleGray / std::max(adapted, kMinLuminance);

    // Post effects run when their bit in the settings' effect mask is set and they pass their
    // own tests (0x51FA10, 0x5201C0, 0x521F10).
    const LyN::World::PostProcessSettings& post = renderSettings.post;
    settings.effects = post.effects;
    const bool gradeOn = (post.effects & kEffectGrade) != 0;
    const bool noiseOn = (post.effects & kEffectNoise) != 0;
    settings.saturation = gradeOn && std::fabs(1.0f - post.saturation) > 1.0f / kByteScale ? post.saturation : 1.0f;
    std::copy(post.zoomBlur, post.zoomBlur + kZoomBlurLanes, settings.zoomBlur);
    settings.remanenceWeight = post.remanenceWeight;
    settings.remanenceCap = post.remanenceCap;
    settings.remanenceScale = post.remanenceScale;
    settings.noise = noiseOn && post.noise > 1.0f / kByteScale ? post.noise : 0.0f;
    std::copy(post.bloomThreshold, post.bloomThreshold + kBloomThresholdLanes, settings.bloomThreshold);
    settings.bloomWeight = post.bloomWeight;
    settings.bloomAlphaWeight = post.bloomAlphaWeight;

    settings.bloomAspect = post.bloomAspect;
    settings.chromaticAberration = post.chromaticAberration;
    settings.refractionFlags = post.refractionFlags;
    ViewSettings::BloomExtra& bloom = settings.bloomExtra;
    bloom.radius = post.bloomRadius;
    bloom.feedback = post.bloomFeedback != 0;
    bloom.feedbackFactor = post.bloomBoosterA;
    bloom.depthFog = post.depthFog;
    bloom.fogBloomRange = post.fogBloomRange;
    bloom.fogColorLow = post.fogColorLow;
    bloom.fogColorHigh = post.fogColorHigh;
    bloom.fogSaturation = post.fogSaturation;
    bloom.mergeScale = post.bloomMergeScale;
    bloom.fogDensity = post.fogDensity;

    bloom.fogDepth[0] = post.fogDepth[0];
    bloom.fogDepth[1] = post.fogDepth[1];
    bloom.fogStrength = post.fogStrength;
    settings.aa = renderSettings.aa;
    settings.camera = renderSettings.camera;
    fogFlagsSet(settings.fog, renderSettings.fog.flags);
    for (int k = 0; k < kRgbChannels; k++) {
        settings.fog.color[k] = f32((renderSettings.fog.color >> (kBitsPerChannel * k)) & kChannelMask) / kByteScale;
    }

    settings.fog.density = renderSettings.fog.density;
    settings.fog.maxFog = renderSettings.fog.maxFog;
    settings.fog.smogDensity = renderSettings.fog.smogDensity;
    settings.fog.smogPower = renderSettings.fog.smogPower;
    settings.fullscreenColor = post.fullscreenColor;
    settings.fullscreenFlags = post.fullscreenFlags;

    settings.fullscreenMaskDefault = post.fullscreenMaskDefault;
    settings.remapMaskDefault = post.remapMaskDefault;
    settings.boxBlurMaskDefault = post.boxBlurMaskDefault;
    settings.border.enabled = renderSettings.border.enabled;
    settings.border.size = renderSettings.border.size;
    for (int k = 0; k < kRgbaChannels; k++) {
        settings.border.rgba[k] =
            f32((renderSettings.border.color >> (kBitsPerChannel * k)) & kChannelMask) / kByteScale;
    }

    std::copy(post.dofNear, post.dofNear + 2, settings.dof.nearRamp);
    std::copy(post.dofFar, post.dofFar + 2, settings.dof.farRamp);
    settings.dof.blurSpread = post.dofBlurSpread;
    settings.dof.border = post.dofBorder;
    for (int i = 0; i < kRemapCurveCount; i++) {
        if (post.remapCurves[i]) settings.remapCurves.exact[i] = assets.curve(post.remapCurves[i]);
        settings.remap |= gradeOn && settings.remapCurves.exact[i] != nullptr;
    }

    for (int k = 0; k < kRgbaChannels; k++) {
        settings.fullscreenRgba[k] = f32((post.fullscreenColor >> (kBitsPerChannel * k)) & kChannelMask) / kByteScale;
    }

    settings.bloomExtra.fogFade = post.depthFog ? 1.0f : 0.0f;  // set by the loader (end of 0x4D4180)
    if (post.vignetteTexture) {
        u32 key = post.vignetteTexture;
        auto vignetteTexture = assets.texture(key);

        // Whether a texture is blank never changes, and this runs for every settings block every frame
        // (setRenderParams): the scan of its pixels is done once per texture, and so is the note
        static std::unordered_map<u32, bool> blankByKey;
        bool useStandIn = false;
        if (vignetteTexture && options.restoreVignette) {
            auto [entry, fresh] = blankByKey.try_emplace(key, false);
            if (fresh) {
                const auto fullTexture =
                    assets.texturePixels(key);  // (the pixels may be on the GPU already and let go)
                entry->second = fullTexture && isBlank(fullTexture->data);
                if (entry->second)
                    LOG_INFO("renderer: vignette %s is blank; using %s instead (deviation, see docs/deviations.md)",
                             assets.library().nameOf(key).c_str(),
                             assets.library().nameOf(kWiiUVignetteStandIn).c_str());
            }

            useStandIn = entry->second;
        }

        if (useStandIn) key = kWiiUVignetteStandIn;
        settings.vignette = id<MTLTexture>::borrow(textureBorrowed(key, assets));
        settings.vignetteKey = key;
        settings.vignetteStrength = post.vignetteStrength;
        settings.vignetteCenter = post.vignetteCenter;
        settings.vignetteWidth = post.vignetteWidth;
    }

    return settings;
}

void Renderer::Impl::setViewSettings(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    sources.clear();
    resolvedBlocks.clear();  // (setRenderParams resolves every block again)
    size_t volumes = 0;
    size_t scripted = 0;
    auto add = [&](const LyN::World::RenderParams& block) -> SettingsSource& {
        SettingsSource& source = sources.emplace_back();
        source.settings = resolveSettings(block.settings, assets);
        source.priority = block.settings.priority;
        source.layer = block.settings.layer;
        source.viewports = block.settings.viewports;
        source.groups = block.settings.groups;
        return source;
    };

    // World modifiers (global) in world order, then the object volumes. The world modifiers a
    // script switches (MDF_ControlApplySet) are sources too, which the render parameters' view
    // picks (setRenderParams); the static mix uses those applied at load. The worlds' own settings
    // blocks aren't a source; the base is the engine's defaults.
    for (const LyN::K3D::SceneRenderParams& worldModifier : scene.worldModifiers) {
        SettingsSource& source = add(worldModifier.params);
        source.key = worldModifier.objectKey;
        source.applied = worldModifier.params.applied;
        if (!source.applied) scripted++;
    }

    volumeSources.assign(scene.renderParams.size(), -1);
    for (size_t i = 0; i < scene.renderParams.size(); ++i) {
        const LyN::K3D::SceneRenderParams& volumeBlock = scene.renderParams[i];
        if (!volumeBlock.params.hasBox) continue;
        // (a volume is registered when its block is applied and its object applies, the manager's rule:
        // K3D/RenderParamsManager.h, setVolumes)
        if (!volumeBlock.params.applied || !volumeBlock.objectApplied) {
            scripted++;
            continue;
        }

        volumeSources[i] = i32(sources.size());
        SettingsSource& source = add(volumeBlock.params);
        source.volume = true;
        source.sceneIndex = u32(i);
        source.objectKey = volumeBlock.objectKey;
        source.worldToLocal = volumeBlock.transform.inverse();
        std::copy(volumeBlock.params.boxNear, volumeBlock.params.boxNear + kBoxAxes, source.nearBox);
        std::copy(volumeBlock.params.boxFar, volumeBlock.params.boxFar + kBoxAxes, source.farBox);
        volumes++;
    }

    LOG_INFO("renderer: render settings from %zu world modifiers and %zu volumes (%zu more wait for scripts)",
             sources.size() - volumes - scripted, volumes, scripted);
}

// The neutral block (mgr+0x4310, 0x6A8AB0): what an effect fades from or to when one side
// of a blend doesn't have it on.
ViewSettings Renderer::Impl::neutralSettings() {
    ViewSettings neutral;
    std::fill(neutral.bloomThreshold, neutral.bloomThreshold + kBloomThresholdLanes, 1.0f);
    neutral.bloomWeight = neutral.bloomAlphaWeight = 0;
    neutral.bloomAspect = 1;
    neutral.bloomExtra.radius = kNeutralBloomRadius;
    neutral.remanenceWeight = neutral.remanenceCap = neutral.remanenceScale = 0;  // 0x6ABFF0

    return neutral;
}

// 0x747600: a volume's weight at the camera. Per axis of the object's scaled space, 1 inside
// the inner box falling to 0 at the outer box; the smallest of the three.
f32 Renderer::Impl::volumeWeight(const SettingsSource& volume, Gear::Vec3 position) {
    return LyN::K3D::RenderParamsManager::boxWeight(volume.worldToLocal, volume.nearBox, volume.farBox, position);
}

// 0x6ACED0: the volumes of one group stacked by layer, highest first, each layer only
// covering what the ones above left. Returns the coverage; the weights become shares.
// (Without a session this is the renderer's; with one, the render parameters' update
// does it at the view's camera: k3d::RenderParamsManager::viewUpdate.)
f32 Renderer::Impl::layerWeights(std::vector<Weighted>& volumes) {
    std::vector<LyN::K3D::RenderParamsManager::Stacked> stacked;
    for (size_t i = 0; i < volumes.size(); ++i) stacked.push_back({u32(i), volumes[i].src->layer, volumes[i].w});
    const f32 coverage = LyN::K3D::RenderParamsManager::stackByLayer(stacked);

    std::vector<Weighted> ordered;
    for (const LyN::K3D::RenderParamsManager::Stacked& entry : stacked) {
        ordered.push_back({volumes[entry.tag].src, entry.weight});
    }

    volumes = std::move(ordered);

    return coverage;
}

u32 Renderer::Impl::lerpBytes(u32 from, u32 to, f32 t) {
    u32 packed = 0;
    for (int k = 0; k < kRgbaChannels; k++) {
        const f32 blended = lerp(f32((from >> (kBitsPerChannel * k)) & kChannelMask),
                                 f32((to >> (kBitsPerChannel * k)) & kChannelMask), t);
        packed |= u32(std::clamp(int(blended + 0.5f), 0, kMaxChannelValue)) << (kBitsPerChannel * k);
    }

    return packed;
}

// One group of `out` from `from` towards `to` by `blend` (0x6A6940's per-group functions). An
// effect that's off on one side fades from or to the neutral values, and stays on until
// the blend is done.
//
// A switch with one arm per group, kept whole: the arms share the two lambdas below and the arms' order is the
// groups' order in the exe.
void Renderer::Impl::blendGroup(u32 group, const ViewSettings& from, const ViewSettings& to, f32 blend,
                                ViewSettings& out, const ViewSettings& neutral) {
    // The side of a blend that has the effect on, or the neutral values
    auto side = [&](const ViewSettings& settings, u32 bit) -> const ViewSettings& {
        return (settings.effects & bit) ? settings : neutral;
    };

    // The output's effect bit: on while either side has it (or only the target's, once the blend is done)
    auto applyEffectBit = [&](u32 bit) {
        const bool on = blend >= 1.0f ? (to.effects & bit) != 0 : ((from.effects | to.effects) & bit) != 0;
        out.effects = on ? (out.effects | bit) : (out.effects & ~bit);
    };

    const f32 clampedBlend = std::clamp(blend, 0.0f, 1.0f);
    switch (group) {
        case Group::kAo:  // 0x6A6940, case 8: +0xC8..+0xD0 copied from the target at once, no fade
            out.ao = to.ao;
            out.aoContrast = to.aoContrast;
            break;
        case Group::kColours:  // 0x6AA330
            for (int i = 0; i < kRgbChannels; i++) {
                out.ambient[i] = lerp(from.ambient[i], to.ambient[i], blend);
                out.fillColor[i] = lerp(from.fillColor[i], to.fillColor[i], blend);
                out.rimColor[i] = lerp(from.rimColor[i], to.rimColor[i], blend);
            }

            out.lightFactor = lerp(from.lightFactor, to.lightFactor, blend);
            out.envIntensity = lerp(from.envIntensity, to.envIntensity, blend);
            for (int i = 0; i < kPrecompGroups; i++) {
                out.precompGroups[i] = lerp(from.precompGroups[i], to.precompGroups[i], blend);
            }

            break;
        case Group::kFog: {  // 0x6AB320
            // The flags word is the two sides' OR'ed until the blend is done, then the target's; a side whose flags
            // word is 0 counts as off (its factor 0) for all six floats (+0x108..+0x11C), the smog's two among them,
            // so a side that is off fades its values in from 0 (or out to 0)
            fogFlagsSet(out.fog, blend >= 1.0f ? to.fog.flags : (from.fog.flags | to.fog.flags));
            const f32 fromSide = from.fog.flags != 0 ? 1.0f : 0.0f, toSide = to.fog.flags != 0 ? 1.0f : 0.0f;
            for (int k = 0; k < kRgbChannels; k++) out.fog.color[k] = lerp(from.fog.color[k], to.fog.color[k], blend);
            out.fog.density = lerp(fromSide * from.fog.density, toSide * to.fog.density, blend);
            out.fog.maxFog = lerp(fromSide * from.fog.maxFog, toSide * to.fog.maxFog, blend);
            out.fog.smogDensity = lerp(fromSide * from.fog.smogDensity, toSide * to.fog.smogDensity, blend);
            out.fog.smogPower = lerp(fromSide * from.fog.smogPower, toSide * to.fog.smogPower, blend);

            break;
        }
        case Group::kBloom: {  // 0x487A60: switches OR'ed, values lerped
            const ViewSettings &fromSide = side(from, kEffectBloom), &toSide = side(to, kEffectBloom);
            for (int i = 0; i < kBloomThresholdLanes; i++) {
                out.bloomThreshold[i] = lerp(fromSide.bloomThreshold[i], toSide.bloomThreshold[i], blend);
            }

            out.bloomWeight = lerp(fromSide.bloomWeight, toSide.bloomWeight, blend);
            out.bloomAlphaWeight = lerp(fromSide.bloomAlphaWeight, toSide.bloomAlphaWeight, blend);
            out.bloomAspect = lerp(fromSide.bloomAspect, toSide.bloomAspect, blend);
            const ViewSettings::BloomExtra &fromBloom = fromSide.bloomExtra, &toBloom = toSide.bloomExtra;
            ViewSettings::BloomExtra& outBloom = out.bloomExtra;
            outBloom.radius = lerp(fromBloom.radius, toBloom.radius, blend);
            outBloom.feedback = blend >= 1.0f ? toBloom.feedback : (fromBloom.feedback || toBloom.feedback);
            outBloom.feedbackFactor = lerp(fromBloom.feedbackFactor, toBloom.feedbackFactor, blend);
            outBloom.depthFog = blend >= 1.0f ? toBloom.depthFog : (fromBloom.depthFog || toBloom.depthFog);
            outBloom.fogBloomRange = lerpBytes(fromBloom.fogBloomRange, toBloom.fogBloomRange, blend);
            outBloom.fogColorLow = lerpBytes(fromBloom.fogColorLow, toBloom.fogColorLow, blend);
            outBloom.fogColorHigh = lerpBytes(fromBloom.fogColorHigh, toBloom.fogColorHigh, blend);
            outBloom.fogSaturation = lerp(fromBloom.fogSaturation, toBloom.fogSaturation, blend);
            outBloom.mergeScale = lerp(fromBloom.mergeScale, toBloom.mergeScale, blend);
            outBloom.fogDensity = lerp(fromBloom.fogDensity, toBloom.fogDensity, blend);
            outBloom.fogDepth[0] = lerp(fromBloom.fogDepth[0], toBloom.fogDepth[0], blend);
            outBloom.fogDepth[1] = lerp(fromBloom.fogDepth[1], toBloom.fogDepth[1], blend);
            outBloom.fogStrength = lerp(fromBloom.fogStrength, toBloom.fogStrength, blend);
            outBloom.fogFade = lerp(fromBloom.fogFade, toBloom.fogFade, blend);
            applyEffectBit(kEffectBloom);

            break;
        }
        case Group::kDof: {  // 0x6A8D70
            const ViewSettings &fromSide = side(from, kEffectDof), &toSide = side(to, kEffectDof);
            for (int i = 0; i < 2; i++) {
                out.dof.nearRamp[i] = lerp(fromSide.dof.nearRamp[i], toSide.dof.nearRamp[i], blend);
                out.dof.farRamp[i] = lerp(fromSide.dof.farRamp[i], toSide.dof.farRamp[i], blend);
            }

            out.dof.blurSpread = lerp(fromSide.dof.blurSpread, toSide.dof.blurSpread, blend);
            out.dof.border = lerp(fromSide.dof.border, toSide.dof.border, blend);
            applyEffectBit(kEffectDof);
            break;
        }
        case Group::kZoomBlur: {  // 0x6A5160 -> 0x6A96E0
            const ViewSettings &fromSide = side(from, kEffectZoomBlur), &toSide = side(to, kEffectZoomBlur);
            for (int i = 0; i < kZoomBlurLanes; ++i) {
                out.zoomBlur[i] = lerp(fromSide.zoomBlur[i], toSide.zoomBlur[i], blend);
            }

            applyEffectBit(kEffectZoomBlur);
            break;
        }
        case Group::kGrade: {  // 0x487E20 + the LUT builder 0x51F140
            const ViewSettings &fromSide = side(from, kEffectGrade), &toSide = side(to, kEffectGrade);
            out.saturation = lerp(fromSide.saturation, toSide.saturation, blend);
            out.remapMaskDefault = lerp(fromSide.remapMaskDefault, toSide.remapMaskDefault, blend);  // 0x487E20: +0x128
            out.remap = blend >= 1.0f ? toSide.remap : (fromSide.remap || toSide.remap);
            out.remapCurves = toSide.remapCurves;

            // 16 samples per channel: y = lerp(from_c(x), to_c(x), b), then the masters the
            // same way, stored as 8-bit texels.
            for (int channel = 0; channel < kRgbChannels; channel++) {
                for (int i = 0; i < kRemapLutSamples; i++) {
                    const f32 x = f32(i) * kRemapLutStep;
                    const f32 y =
                        lerp(fromSide.remapCurves.eval(channel, x), toSide.remapCurves.eval(channel, x), blend);
                    f32 master = std::fabs(lerp(fromSide.remapCurves.eval(kMasterCurve, y),
                                                toSide.remapCurves.eval(kMasterCurve, y), blend));

                    master = std::clamp(master, 0.0f, 1.0f);
                    out.remapLut[i][channel] = f32(int(master * kByteScale + 0.5f)) / kByteScale;
                }
            }

            applyEffectBit(kEffectGrade);
            break;
        }
        case Group::kNoise: {  // 0x6A9110
            const ViewSettings &fromSide = side(from, kEffectNoise), &toSide = side(to, kEffectNoise);
            out.noise = lerp(fromSide.noise, toSide.noise, clampedBlend);
            applyEffectBit(kEffectNoise);
            break;
        }
        case Group::kAntiAliasing:  // instant
            out.aa = to.aa;
            out.effects = to.aa.enabled ? (out.effects | kEffectAntiAliasing) : (out.effects & ~kEffectAntiAliasing);
            break;
        case Group::kCamera:  // instant: the ten fields +0xD4..+0xF8 copied
            out.camera = to.camera;
            break;

        // 0x6A5010: the effect off on both sides, nothing runs (the output keeps its old texture); else 0x6A94F0
        case Group::kVignette: {
            const ViewSettings &fromSide = side(from, kEffectVignette), &toSide = side(to, kEffectVignette);
            const bool blends = ((from.effects | to.effects) & kEffectVignette) != 0;
            if (blends) {
                // 0x6A94F0: the new texture is the target's, the old one the outgoing side's while the two differ
                // (else the output's own, kept from the last blend: `from` here is that output, copied at the
                // switch), and the factor is the group's, unclamped; the strength, centre and width go by the
                // clamped one
                if (fromSide.vignetteKey != toSide.vignetteKey) {
                    out.vignetteOld = fromSide.vignette;
                    out.vignetteOldKey = fromSide.vignetteKey;
                } else {
                    out.vignetteOld = from.vignetteOld;
                    out.vignetteOldKey = from.vignetteOldKey;
                }

                out.vignette = toSide.vignette;
                out.vignetteKey = toSide.vignetteKey;
                out.vignetteBlend = blend;
                out.vignetteStrength = lerp(fromSide.vignetteStrength, toSide.vignetteStrength, clampedBlend);
                out.vignetteCenter = lerp(fromSide.vignetteCenter, toSide.vignetteCenter, clampedBlend);
                out.vignetteWidth = lerp(fromSide.vignetteWidth, toSide.vignetteWidth, clampedBlend);
                if (blend >=
                    1.0f) {  // the blend is done (0x6A5010 calls 0x6A8950): the target's, the old texture let go
                    out.vignetteOld = nil;
                    out.vignetteOldKey = 0;
                    out.vignetteBlend = 1.0f;
                    out.vignetteStrength = toSide.vignetteStrength;
                    out.vignetteCenter = toSide.vignetteCenter;
                    out.vignetteWidth = toSide.vignetteWidth;
                }
            } else {
                out.vignette = nil;
                out.vignetteKey = 0;
                out.vignetteOld = from.vignetteOld;
                out.vignetteOldKey = from.vignetteOldKey;
            }

            applyEffectBit(kEffectVignette);
            break;
        }
        case Group::kRemanence: {  // 0x6A4C50 -> 0x6A9260: weight, cap and scale lerped (the factor unclamped)
            const ViewSettings &fromSide = side(from, kEffectRemanence), &toSide = side(to, kEffectRemanence);
            out.remanenceWeight = lerp(fromSide.remanenceWeight, toSide.remanenceWeight, blend);
            out.remanenceCap = lerp(fromSide.remanenceCap, toSide.remanenceCap, blend);
            out.remanenceScale = lerp(fromSide.remanenceScale, toSide.remanenceScale, blend);
            applyEffectBit(kEffectRemanence);

            break;
        }
        case Group::kFullscreenColor: {  // 0x487FB0: a side without it has the other's colour, alpha 0
            f32 fromColour[kRgbaChannels];
            f32 toColour[kRgbaChannels];
            std::copy(from.fullscreenRgba, from.fullscreenRgba + kRgbaChannels, fromColour);
            std::copy(to.fullscreenRgba, to.fullscreenRgba + kRgbaChannels, toColour);
            if (!(from.effects & kEffectFullscreenColor)) {
                std::copy(toColour, toColour + kRgbChannels, fromColour);
                fromColour[3] = 0;
            }

            if (!(to.effects & kEffectFullscreenColor)) {
                std::copy(fromColour, fromColour + kRgbChannels, toColour);
                toColour[3] = 0;
            }

            // 0x487FB0: the flags OR'ed, the mask default (+0x2EC) lerped; the colour's side-without rule is above
            out.fullscreenFlags = from.fullscreenFlags | to.fullscreenFlags;
            out.fullscreenMaskDefault = lerp(from.fullscreenMaskDefault, to.fullscreenMaskDefault, blend);

            // ... packed back into +0x2E8 (0xB60370: each channel x 255 rounded, 1 and over 255, 0 and under 0)
            out.fullscreenColor = 0;
            for (int k = 0; k < kRgbaChannels; k++) {
                out.fullscreenRgba[k] = lerp(fromColour[k], toColour[k], blend);
                const f32 channel = out.fullscreenRgba[k];

                // The nested ternary stays: an if chain compiles to other instructions here
                const u32 byte = channel >= 1.0f  ? kChannelMask
                                 : channel > 0.0f ? u32(channel * kByteScale + 0.5f) & kChannelMask
                                                  : 0u;

                out.fullscreenColor |= byte << (kBitsPerChannel * k);
            }

            applyEffectBit(kEffectFullscreenColor);
            break;
        }
        case Group::kChromatic: {  // 0x487DF0
            const ViewSettings &fromSide = side(from, kEffectChromatic), &toSide = side(to, kEffectChromatic);
            out.chromaticAberration = lerp(fromSide.chromaticAberration, toSide.chromaticAberration, blend);
            applyEffectBit(kEffectChromatic);
            break;
        }
        case Group::kBorder:  // 0x489070: the switches OR'ed, the size and the colour lerped
            out.border.enabled = from.border.enabled | to.border.enabled;
            out.border.size = lerp(from.border.size, to.border.size, blend);
            for (int k = 0; k < kRgbaChannels; k++) {
                out.border.rgba[k] = lerp(from.border.rgba[k], to.border.rgba[k], blend);
            }

            break;
        case Group::kRefraction:  // 0x6A4B10: the flags switch to the incoming side's at once
            out.refractionFlags = side(to, kEffectRefraction).refractionFlags;
            applyEffectBit(kEffectRefraction);
            break;
        default:
            break;
    }
}

// The volumes' composite for one group (0x6AC490): colours, bloom and the grade are the
// share-weighted sums of the volumes (bloom and grade only from volumes that have them on);
// any other group a volume claims comes out neutral and off.
//
// A switch with one arm per group, kept whole like blendGroup.
void Renderer::Impl::compositeGroup(u32 group, const std::vector<Weighted>& volumes, ViewSettings& composite) {
    switch (group) {
        case Group::kColours:
            std::fill(composite.ambient, composite.ambient + kRgbChannels, 0.0f);
            std::fill(composite.rimColor, composite.rimColor + kRgbChannels, 0.0f);
            std::fill(composite.fillColor, composite.fillColor + kRgbChannels, 0.0f);
            composite.lightFactor = composite.envIntensity = 0;
            std::fill(composite.precompGroups, composite.precompGroups + kPrecompGroups, 0.0f);
            for (const Weighted& volume : volumes) {
                const ViewSettings& volumeSettings = volume.src->settings;
                for (int i = 0; i < kRgbChannels; i++) {
                    composite.ambient[i] += volume.w * volumeSettings.ambient[i];
                    composite.fillColor[i] += volume.w * volumeSettings.fillColor[i];
                    composite.rimColor[i] += volume.w * volumeSettings.rimColor[i];
                }

                composite.lightFactor += volume.w * volumeSettings.lightFactor;
                composite.envIntensity += volume.w * volumeSettings.envIntensity;
                for (int i = 0; i < kPrecompGroups; i++) {
                    composite.precompGroups[i] += volume.w * volumeSettings.precompGroups[i];  // 0x6A98B0
                }
            }

            break;
        case Group::kFog: {  // 0x6AADC0
            // From zeros (0x48A7A0). The flags word (and the smog texture) is the one of the volume whose priority
            // is the highest so far in the group's list (`0x6AADC0`'s fourth argument: the composite's priority byte
            // below the volume's, which then takes it: a tie keeps the first); the colour and the six floats are
            // the share-weighted sums of every volume, the smog's two included whatever its own flags
            composite.fog = {};
            fogFlagsSet(composite.fog, 0);
            std::fill(composite.fog.color, composite.fog.color + kRgbChannels, 0.0f);
            composite.fog.smogDensity = composite.fog.smogPower = 0;
            u8 compositePriority = 0;
            for (const Weighted& volume : volumes) {
                const ViewSettings::Fog& volumeFog = volume.src->settings.fog;
                if (compositePriority < volume.src->priority) {
                    compositePriority = volume.src->priority;
                    fogFlagsSet(composite.fog, volumeFog.flags);
                }

                composite.fog.smogDensity += volume.w * volumeFog.smogDensity;
                composite.fog.smogPower += volume.w * volumeFog.smogPower;
                for (int k = 0; k < kRgbChannels; k++) composite.fog.color[k] += volume.w * volumeFog.color[k];
                composite.fog.density += volume.w * volumeFog.density;
                composite.fog.maxFog += volume.w * volumeFog.maxFog;
            }

            break;
        }
        case Group::kBloom: {
            ViewSettings zeroed;  // the composite starts from zeros (0x48A7A0)
            std::fill(zeroed.bloomThreshold, zeroed.bloomThreshold + kBloomThresholdLanes, 0.0f);
            zeroed.bloomWeight = zeroed.bloomAlphaWeight = zeroed.bloomAspect = 0;
            zeroed.bloomExtra = {};
            zeroed.bloomExtra.radius = zeroed.bloomExtra.feedbackFactor = 0;
            zeroed.bloomExtra.fogSaturation = zeroed.bloomExtra.mergeScale = zeroed.bloomExtra.fogDensity =
                zeroed.bloomExtra.fogStrength = 0;
            zeroed.bloomExtra.fogDepth[0] = zeroed.bloomExtra.fogDepth[1] = 0;
            f32 rangeSums[kRgbChannels] = {};
            f32 lowSums[kRgbChannels] = {};
            f32 highSums[kRgbChannels] = {};

            for (const Weighted& volume : volumes) {
                const ViewSettings& volumeSettings = volume.src->settings;
                if (!(volumeSettings.effects & kEffectBloom)) continue;
                zeroed.effects |= kEffectBloom;
                for (int i = 0; i < kBloomThresholdLanes; i++) {
                    zeroed.bloomThreshold[i] += volume.w * volumeSettings.bloomThreshold[i];
                }

                zeroed.bloomWeight += volume.w * volumeSettings.bloomWeight;
                zeroed.bloomAlphaWeight += volume.w * volumeSettings.bloomAlphaWeight;
                zeroed.bloomAspect += volume.w * volumeSettings.bloomAspect;
                const ViewSettings::BloomExtra& volumeBloom = volumeSettings.bloomExtra;
                ViewSettings::BloomExtra& sumBloom = zeroed.bloomExtra;
                sumBloom.radius += volume.w * volumeBloom.radius;
                sumBloom.feedback |= volumeBloom.feedback;
                sumBloom.feedbackFactor += volume.w * volumeBloom.feedbackFactor;
                sumBloom.depthFog |= volumeBloom.depthFog;
                for (int k = 0; k < kRgbChannels; k++) {
                    rangeSums[k] += volume.w * f32((volumeBloom.fogBloomRange >> (kBitsPerChannel * k)) & kChannelMask);
                    lowSums[k] += volume.w * f32((volumeBloom.fogColorLow >> (kBitsPerChannel * k)) & kChannelMask);
                    highSums[k] += volume.w * f32((volumeBloom.fogColorHigh >> (kBitsPerChannel * k)) & kChannelMask);
                }

                sumBloom.fogSaturation += volume.w * volumeBloom.fogSaturation;
                sumBloom.mergeScale += volume.w * volumeBloom.mergeScale;
                sumBloom.fogDensity += volume.w * volumeBloom.fogDensity;
                sumBloom.fogDepth[0] += volume.w * volumeBloom.fogDepth[0];
                sumBloom.fogDepth[1] += volume.w * volumeBloom.fogDepth[1];
                sumBloom.fogStrength += volume.w * volumeBloom.fogStrength;
                sumBloom.fogFade += volume.w * volumeBloom.fogFade;
            }

            auto packChannels = [](const f32 sums[kRgbChannels]) {
                u32 packed = 0;
                for (int k = 0; k < kRgbChannels; k++) {
                    packed |= u32(std::clamp(int(sums[k] + 0.5f), 0, kMaxChannelValue)) << (kBitsPerChannel * k);
                }

                return packed;
            };

            zeroed.bloomExtra.fogBloomRange = packChannels(rangeSums);
            zeroed.bloomExtra.fogColorLow = packChannels(lowSums);
            zeroed.bloomExtra.fogColorHigh = packChannels(highSums);
            std::copy(zeroed.bloomThreshold, zeroed.bloomThreshold + kBloomThresholdLanes, composite.bloomThreshold);
            composite.bloomWeight = zeroed.bloomWeight;
            composite.bloomAlphaWeight = zeroed.bloomAlphaWeight;
            composite.bloomAspect = zeroed.bloomAspect;
            composite.bloomExtra = zeroed.bloomExtra;
            composite.effects = (composite.effects & ~kEffectBloom) | (zeroed.effects & kEffectBloom);

            break;
        }
        case Group::kGrade: {
            ViewSettings::RemapCurves curves;
            curves.sampled = true;
            f32 saturationSum = 0;
            bool anyOn = false;
            for (const Weighted& volume : volumes) {
                const ViewSettings& volumeSettings = volume.src->settings;
                if (!(volumeSettings.effects & kEffectGrade)) continue;
                anyOn = true;
                saturationSum += volume.w * volumeSettings.saturation;
                for (int k = 0; k < kRemapCurveCount; k++) {
                    for (int i = 0; i < kRemapLutSamples; i++) {
                        curves.samples[k][i] +=
                            volume.w * volumeSettings.remapCurves.eval(k, f32(i) / kRemapLastSample);
                    }
                }
            }

            composite.remapCurves = curves;
            composite.saturation = saturationSum;
            composite.remap = anyOn;
            composite.effects = anyOn ? (composite.effects | kEffectGrade) : (composite.effects & ~kEffectGrade);

            break;
        }
        default: {  // claimed with the neutral values, effect off
            // The group, the effect bit it turns off
            static const u32 effectOf[][2] = {
                {Group::kZoomBlur, kEffectZoomBlur},   {Group::kDof, kEffectDof},
                {Group::kNoise, kEffectNoise},         {Group::kRemanence, kEffectRemanence},
                {Group::kVignette, kEffectVignette},   {Group::kFullscreenColor, kEffectFullscreenColor},
                {Group::kChromatic, kEffectChromatic}, {Group::kRefraction, kEffectRefraction}};
            const ViewSettings neutral = neutralSettings();

            blendGroup(group, neutral, neutral, 1.0f, composite, neutral);
            for (const auto& entry : effectOf) {
                if (entry[0] == group) composite.effects &= ~entry[1];
            }

            if (group == Group::kAntiAliasing) {
                composite.aa.enabled = false;
                composite.effects &= ~kEffectAntiAliasing;
            }

            break;
        }
    }
}

// A group's values for a block, as a blend's side: a world modifier's settings (the neutral values when it doesn't
// have the group), the volumes' composite built from the shares it had (0x6AC490), or the defaults
ViewSettings Renderer::Impl::blockSettings(u32 key, const std::vector<LyN::K3D::RenderParamsManager::Share>& shares,
                                           u32 group, const ViewSettings& base, const ViewSettings& neutral) {
    if (LyN::K3D::RenderParamsManager::isComposite(key)) {
        const int groupIndex = std::countr_zero(group);
        std::vector<Weighted> volumes;
        for (const LyN::K3D::RenderParamsManager::Share& share : shares) {
            if (share.group != groupIndex || share.volume >= volumeSources.size() || volumeSources[share.volume] < 0) {
                continue;
            }

            volumes.push_back({&sources[size_t(volumeSources[share.volume])], share.share});
        }

        ViewSettings composite = neutral;
        compositeGroup(group, volumes, composite);
        return composite;
    }

    if (key) {
        for (const SettingsSource& source : sources) {
            if (!source.volume && source.key == key) return (source.groups & group) ? source.settings : neutral;
        }
    }

    return base;
}

// The output a group's blend starts from (0x6A7C50's copy): the block it was blending to, over the origin that blend
// started from, at the factor it had reached
ViewSettings Renderer::Impl::originSettings(const LyN::K3D::RenderParamsManager::Origin* origin, u32 group,
                                            const ViewSettings& base, const ViewSettings& neutral) {
    if (!origin) return base;

    const ViewSettings leaf = blockSettings(origin->key, origin->shares, group, base, neutral);
    if (!origin->from) return leaf;

    ViewSettings out = base;
    blendGroup(group, originSettings(origin->from.get(), group, base, neutral), leaf, origin->b, out, neutral);

    return out;
}

// 0x6A6940 for one view of a session: per parameter group, the block its fade shows (the world blocks and the
// volumes' composite the render parameters' update chose: k3d::RenderParamsManager::viewUpdate), blended from the
// output the view showed at the group's last switch (0x6A7C50) by t * lerp(from strength, to strength, t),
// t = (now - start) / duration at once for a duration of 0 (the blocks' strengths are 1, the composite's its
// coverage). So a group the composite takes over from a block that went (the cinematics' parameters at the end of
// their event) cross-fades over the block's fade-out, and between two blocks of one priority (a tie) it holds the
// output it had at the switch, as the exe's does.
void Renderer::Impl::settingsFromFades(ViewSettings& settings, f32* coverage, int* winnerPriority) {
    const ViewSettings base;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    const ViewSettings neutral = neutralSettings();
    for (u32 group : kResolvedGroups) {
        const int groupIndex = std::countr_zero(group);
        const LyN::K3D::RenderParamsManager::Fade& fade = renderParams.fades[groupIndex];
        const bool showsComposite = LyN::K3D::RenderParamsManager::isComposite(fade.to);

        // The composite the group shows: this view's, or an earlier view's of the frame's shared list
        const LyN::K3D::RenderParamsManager::Composite& composite =
            renderParams.shared[showsComposite ? LyN::K3D::RenderParamsManager::compositeView(fade.to) : 0];
        const f32 toStrength = showsComposite ? composite.strength[groupIndex] : 1.0f;  // +0x24 + g * 4
        const ViewSettings from = originSettings(fade.origin.get(), group, base, neutral);
        const ViewSettings to = blockSettings(fade.to, composite.shares, group, base, neutral);
        const f32 blend = LyN::K3D::RenderParamsManager::blendFactor(renderParams.now, fade, toStrength);

        blendGroup(group, from, to, blend, settings, neutral);
        if (group == Group::kBloom)
            settings.bloomBlend = blend;  // 0x487A60: this+0xB0 = t x lerp(from strength, to strength, t)
        winnerPriority[groupIndex] = renderParams.priority[groupIndex];
        coverage[groupIndex] = showsComposite ? toStrength : 0.0f;
    }
}

// Without a session (a --wog view, --map): per group the highest-priority world modifier applied at load, with the
// volumes' composite, weighted here at the camera `position`, blended over it by its coverage when the composite's
// priority is at least as high; no block switches, so there are no cross-fades.
void Renderer::Impl::settingsFromSources(Gear::Vec3 position, ViewSettings& settings, f32* coverage,
                                         int* winnerPriority) {
    const ViewSettings base;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    const ViewSettings neutral = neutralSettings();

    std::vector<Weighted> active;
    for (const SettingsSource& source : sources) {
        if (!source.volume) continue;

        const f32 weight = volumeWeight(source, position);
        if (weight > 0) active.push_back({&source, weight});
    }

    // The composite's priority: the highest of the volumes feeding colours, fog, bloom or grade.
    int compositePriority = -1;
    for (const Weighted& volume : active) {
        if (volume.src->groups & (Group::kColours | Group::kFog | Group::kBloom | Group::kGrade)) {
            compositePriority = std::max(compositePriority, int(volume.src->priority));
        }
    }

    // The views the composite shows in (0x6AC490, group bit 0): from its reset 0xFF (0x48A7A0); with
    // a volume claiming the group, its groups take bit 0 and each of them with a share and a layer
    // above the composite's +4 (0 through the group: that branch never raises it) gives its viewports
    // byte, so the last in the stacked order. The view's update (0x6A6940) leaves a block out of every
    // group when that byte lacks the view's bit: the F1 volumes' composite never reaches the minimap's
    // picture in picture (view 1)
    bool compositeSeen = true;
    {
        std::vector<Weighted> viewportVolumes;
        for (const Weighted& volume : active) {
            if (volume.src->groups & kViewportsGroup) viewportVolumes.push_back(volume);
        }

        if (!viewportVolumes.empty()) {
            layerWeights(viewportVolumes);
            u8 viewports = kAllViewports;
            for (const Weighted& volume : viewportVolumes) {
                if (0 < volume.src->layer && 0.0f < volume.w) viewports = volume.src->viewports;
            }

            compositeSeen = (viewports >> (viewIndex & kViewIndexMask)) & 1;
        }
    }

    for (u32 group : kResolvedGroups) {
        const int groupIndex = std::countr_zero(group);
        int priority = 0;
        const ViewSettings* winner = &base;

        for (const SettingsSource& source : sources) {
            if (!source.volume && source.applied && (source.groups & group) && source.priority >= priority) {
                winner = &source.settings;
                priority = source.priority;
            }
        }

        std::vector<Weighted> groupVolumes;
        for (const Weighted& volume : active) {
            if (compositeSeen && (volume.src->groups & group)) groupVolumes.push_back(volume);
        }

        f32 groupCoverage = groupVolumes.empty() ? 0.0f : layerWeights(groupVolumes);
        if (groupCoverage > 0 && compositePriority >= priority) {
            ViewSettings composite = neutral;
            compositeGroup(group, groupVolumes, composite);
            blendGroup(group, *winner, composite, groupCoverage, settings, neutral);
            winnerPriority[groupIndex] = compositePriority;

            // the composite's strength is its coverage, its fade 0
            if (group == Group::kBloom) settings.bloomBlend = groupCoverage;
        } else {
            blendGroup(group, *winner, *winner, 1.0f, settings, neutral);
            winnerPriority[groupIndex] = priority;
            groupCoverage = 0;

            // no cross-fade without a session
            if (group == Group::kBloom) settings.bloomBlend = 1;
        }

        coverage[groupIndex] = groupCoverage;
    }
}

// The settings of the view being drawn at its camera `position`: with a session, the render parameters' update's choice
// of block per group and their cross-fades (settingsFromFades); without, the static mix (settingsFromSources)
ViewSettings Renderer::Impl::settingsAt(Gear::Vec3 position) {
    ViewSettings settings;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    f32 coverage[kGroupSlots] = {};
    int winnerPriority[kGroupSlots] = {};

    if (renderParams.updated)
        settingsFromFades(settings, coverage, winnerPriority);
    else
        settingsFromSources(position, settings, coverage, winnerPriority);

    if (const char* value = Gear::switchGet("ZD_FOG")) {  // debug: force fog "density,max"
        settings.fog.on = true;
        std::sscanf(value, "%f,%f", &settings.fog.density, &settings.fog.maxFog);
    }

    if (const char* value = Gear::switchGet("ZD_FORCE_REFRACTION")) {  // debug: refraction on, with these flags
        settings.effects |= kEffectRefraction;
        settings.refractionFlags = u32(std::strtoul(value, nullptr, 0));
    }

    // debug: the fullscreen colour "r,g,b,a[,mask default]" in 0..255
    if (const char* value = Gear::switchGet("ZD_FORCE_FULLSCREEN_COLOR")) {
        f32 c[kForcedFullscreenValues] = {0, 0, 0, kForcedFullscreenAlpha, kForcedFullscreenMaskDefault};
        std::sscanf(value, "%f,%f,%f,%f,%f", &c[0], &c[1], &c[2], &c[3], &c[4]);
        settings.effects |= kEffectFullscreenColor;
        settings.fullscreenColor = 0;
        for (int k = 0; k < kRgbaChannels; k++) {
            settings.fullscreenRgba[k] = c[k] / kByteScale;
            settings.fullscreenColor |= u32(std::clamp(int(c[k] + 0.5f), 0, kMaxChannelValue)) << (kBitsPerChannel * k);
        }

        settings.fullscreenMaskDefault = c[4] / kByteScale;
        settings.fullscreenFlags = 1;
    }

    if (const char* value = Gear::switchGet("ZD_FORCE_AO")) {  // debug: the AO switch on, with this contrast
        settings.ao = true;
        settings.aoContrast = f32(std::atof(value));
    }

    if (Gear::switchGet("ZD_LOG_VIEW")) {
        // The render parameters' groups still cross-fading (setRenderParams)
        for (u32 g = 0; renderParams.updated && g < LyN::K3D::RenderParamsManager::kGroups; ++g) {
            const LyN::K3D::RenderParamsManager::Fade& fade = renderParams.fades[g];
            const f32 t = fade.duration > 0 ? (renderParams.now - fade.start) / fade.duration : 1.0f;
            if (t < 1.0f)
                Gear::traceWrite(Gear::Channel::ViewSettings,
                                 "view settings: group %#x fading %08X -> %08X, %.2f of %.2f s\n", 1u << g, fade.from,
                                 fade.to, renderParams.now - fade.start, fade.duration);
        }

        auto info = [&](u32 group) {
            const int groupIndex = std::countr_zero(group);
            return Gear::format("%d%s", winnerPriority[groupIndex],
                                coverage[groupIndex] > 0 ? Gear::format(" (volumes %.2f)", coverage[groupIndex]).c_str()
                                                         : "");
        };

        Gear::traceWrite(
            Gear::Channel::ViewSettings,
            "view settings: effects %05X; priorities colours %s, bloom %s, grade %s, noise %s, vignette %s, "
            "chromatic %s, AA %s, refraction %s (flags %X); bloom threshold %.2f %.2f %.2f %.2f weight %.2f "
            "radius %.1f, depth fog %s "
            "(bloom x%.2f); saturation %.2f; chromatic %.2f; light factor %.2f, precomputed %.2f %.2f %.2f %.2f; "
            "fog %s (density %.0f, max %.2f), colour %.2f %.2f %.2f; smog %s (density %.1f, power %.2f); "
            "camera %s: clip %.3f..%.0f, object distance %.0f, distance scale %.0f%%\n",
            settings.effects, info(Group::kColours).c_str(), info(Group::kBloom).c_str(), info(Group::kGrade).c_str(),
            info(Group::kNoise).c_str(), info(Group::kVignette).c_str(), info(Group::kChromatic).c_str(),
            info(Group::kAntiAliasing).c_str(), info(Group::kRefraction).c_str(), settings.refractionFlags,
            settings.bloomThreshold[0], settings.bloomThreshold[1], settings.bloomThreshold[2],
            settings.bloomThreshold[3], settings.bloomWeight, settings.bloomExtra.radius,
            settings.bloomExtra.depthFog ? "on" : "off", settings.bloomExtra.mergeScale, settings.saturation,
            settings.chromaticAberration, settings.lightFactor, settings.precompGroups[0], settings.precompGroups[1],
            settings.precompGroups[2], settings.precompGroups[3], settings.fog.on ? "on" : "off", settings.fog.density,
            settings.fog.maxFog, settings.fog.color[0], settings.fog.color[1], settings.fog.color[2],
            settings.fog.smog ? "on" : "off", settings.fog.smogDensity, settings.fog.smogPower,
            info(Group::kCamera).c_str(), settings.camera.near, settings.camera.far, settings.camera.objectDistance,
            settings.camera.distanceScale);

        Gear::traceWrite(Gear::Channel::ViewSettings, "view AO: %s, contrast %.3f, group 0x8 priority %s\n",
                         settings.ao ? "on" : "off", settings.aoContrast, info(Group::kAo).c_str());
        auto textureName = [&](u32 key) { return key && assets ? assets->library().nameOf(key) : std::string("-"); };
        Gear::traceWrite(
            Gear::Channel::ViewSettings,
            "view vignette: %s (strength %.3f, centre %.3f, width %.3f) old %s blend %.3f; remanence %s weight "
            "%.3f cap %.3f scale %.3f\n",
            (settings.effects & kEffectVignette) ? textureName(settings.vignetteKey).c_str() : "off",
            settings.vignetteStrength, settings.vignetteCenter, settings.vignetteWidth,
            textureName(settings.vignetteOldKey).c_str(), settings.vignetteBlend,
            (settings.effects & kEffectRemanence) ? "on" : "off", settings.remanenceWeight, settings.remanenceCap,
            settings.remanenceScale);
    }

    return settings;
}

}  // namespace Host::Render
