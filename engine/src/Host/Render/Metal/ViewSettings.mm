// Render settings: the world modifiers and render-parameter volumes, combined per view.
#include "Render/Metal/renderer_impl.h"

#include <bit>
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

// A DXT5 texture whose every block is zero: the PC build's LGT_vignette.PC.tdt.
bool Renderer::Impl::isBlank(const LyN::K3D::TextureData& t) {
    if (t.levels.empty()) return true;
    for (u8 b : t.levels[0].pixels) {
        if (b != 0 && b != 0xAA) return false;  // 0xAA: the index bytes of an all-zero block
    }

    return true;
}

ViewSettings Renderer::Impl::resolveSettings(const LyN::World::RenderSettings& rs, LyN::K3D::Assets& assets) {
    ViewSettings v;
    for (int i = 0; i < 3; i++) {
        v.ambient[i] = f32((rs.ambient >> (8 * i)) & 0xFF) / 255.0f;
        v.fillColor[i] = f32((rs.color9C >> (8 * i)) & 0xFF) / 255.0f;
        v.rimColor[i] = f32((rs.rimColor >> (8 * i)) & 0xFF) / 255.0f;
    }

    v.lightFactor = rs.lightFactor;
    std::copy(rs.precompGroups, rs.precompGroups + 4, v.precompGroups);
    v.envIntensity = rs.envIntensity;
    v.ao = rs.ao.enabled != 0;
    v.aoContrast = rs.ao.contrast;

    // ReadExposure: the adapted luminance is clamped to t_LuminanceControl.xy. Eye adaptation
    // isn't done, so the measured luminance is taken as 1 before the clamp.
    const f32* lc = rs.hdr.luminanceControl;
    f32 adapted = std::clamp(1.0f, lc[0], std::max(lc[0], lc[1]));
    v.exposure = kMiddleGray / std::max(adapted, 1e-3f);

    // Post effects run when their bit in the settings' effect mask is set and they pass their
    // own tests (0x51FA10, 0x5201C0, 0x521F10).
    const LyN::World::PostProcessSettings& pp = rs.post;
    v.effects = pp.effects;
    const bool grade = (pp.effects & 0x10) != 0, noiseOn = (pp.effects & 0x20) != 0;
    v.saturation = grade && std::fabs(1.0f - pp.saturation) > 1.0f / 255.0f ? pp.saturation : 1.0f;
    std::copy(pp.zoomBlur, pp.zoomBlur + 4, v.zoomBlur);
    v.remanenceWeight = pp.remanenceWeight;
    v.remanenceCap = pp.remanenceCap;
    v.remanenceScale = pp.remanenceScale;
    v.noise = noiseOn && pp.noise > 1.0f / 255.0f ? pp.noise : 0.0f;
    std::copy(pp.bloomThreshold, pp.bloomThreshold + 4, v.bloomThreshold);
    v.bloomWeight = pp.bloomWeight;
    v.bloomAlphaWeight = pp.bloomAlphaWeight;

    v.bloomAspect = pp.bloomAspect;
    v.chromaticAberration = pp.chromaticAberration;
    v.refractionFlags = pp.refractionFlags;
    ViewSettings::BloomExtra& b = v.bloomExtra;
    b.radius = pp.bloomRadius;
    b.feedback = pp.bloomFeedback != 0;
    b.feedbackFactor = pp.bloomBoosterA;
    b.depthFog = pp.depthFog;
    b.fogBloomRange = pp.fogBloomRange;
    b.fogColorLow = pp.fogColorLow;
    b.fogColorHigh = pp.fogColorHigh;
    b.fogSaturation = pp.fogSaturation;
    b.mergeScale = pp.bloomMergeScale;
    b.fogDensity = pp.fogDensity;

    b.fogDepth[0] = pp.fogDepth[0];
    b.fogDepth[1] = pp.fogDepth[1];
    b.fogStrength = pp.fogStrength;
    v.aa = rs.aa;
    v.camera = rs.camera;
    v.fog.on = (rs.fog.flags & 1) != 0;
    for (int k = 0; k < 3; k++) v.fog.color[k] = f32((rs.fog.color >> (8 * k)) & 0xFF) / 255.0f;
    v.fog.density = rs.fog.density;
    v.fog.maxFog = rs.fog.maxFog;
    v.fog.smog = (rs.fog.flags & 0x20) && !(rs.fog.flags & 0x40000000);
    v.fog.smogDensity = rs.fog.smogDensity;
    v.fog.smogPower = rs.fog.smogPower;
    v.fullscreenColor = pp.fullscreenColor;
    v.fullscreenFlags = pp.fullscreenFlags;

    v.fullscreenMaskDefault = pp.fullscreenMaskDefault;
    v.remapMaskDefault = pp.remapMaskDefault;
    v.boxBlurMaskDefault = pp.boxBlurMaskDefault;
    v.border.enabled = rs.border.enabled;
    v.border.size = rs.border.size;
    for (int k = 0; k < 4; k++) v.border.rgba[k] = f32((rs.border.color >> (8 * k)) & 0xFF) / 255.0f;
    std::copy(pp.dofNear, pp.dofNear + 2, v.dof.nearRamp);
    std::copy(pp.dofFar, pp.dofFar + 2, v.dof.farRamp);
    v.dof.blurSpread = pp.dofBlurSpread;
    v.dof.border = pp.dofBorder;
    for (int i = 0; i < 4; i++) {
        if (pp.remapCurves[i]) v.remapCurves.exact[i] = assets.curve(pp.remapCurves[i]);
        v.remap |= grade && v.remapCurves.exact[i] != nullptr;
    }

    for (int k = 0; k < 4; k++) v.fullscreenRgba[k] = f32((pp.fullscreenColor >> (8 * k)) & 0xFF) / 255.0f;
    v.bloomExtra.fogFade = pp.depthFog ? 1.0f : 0.0f;  // set by the loader (end of 0x4D4180)
    if (pp.vignetteTexture) {
        u32 key = pp.vignetteTexture;
        auto t = assets.texture(key);

        // Whether a texture is blank never changes, and this runs for every settings block every frame
        // (setRenderParams): the scan of its pixels is done once per texture, and so is the note
        static std::unordered_map<u32, bool> blank;
        bool useStandIn = false;
        if (t && options.restoreVignette) {
            auto [at, fresh] = blank.try_emplace(key, false);
            if (fresh) {
                const auto full = assets.texturePixels(key);  // (the pixels may be on the GPU already and let go)
                at->second = full && isBlank(full->data);
                if (at->second)
                    LOG_INFO("renderer: vignette %s is blank; using %s instead (deviation, see docs/deviations.md)",
                             assets.library().nameOf(key).c_str(),
                             assets.library().nameOf(kWiiUVignetteStandIn).c_str());
            }

            useStandIn = at->second;
        }

        if (useStandIn) key = kWiiUVignetteStandIn;
        v.vignette = texture(key, assets);
        v.vignetteKey = key;
        v.vignetteStrength = pp.vignetteStrength;
        v.vignetteCenter = pp.vignetteCenter;
        v.vignetteWidth = pp.vignetteWidth;
    }

    return v;
}

void Renderer::Impl::setViewSettings(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    sources.clear();
    resolvedBlocks.clear();  // (setRenderParams resolves every block again)
    size_t volumes = 0, scripted = 0;
    auto add = [&](const LyN::World::RenderParams& rp) -> SettingsSource& {
        SettingsSource& src = sources.emplace_back();
        src.settings = resolveSettings(rp.settings, assets);
        src.priority = rp.settings.priority;
        src.layer = rp.settings.layer;
        src.viewports = rp.settings.viewports;
        src.groups = rp.settings.groups;
        return src;
    };

    // World modifiers (global) in world order, then the object volumes. The world modifiers a
    // script switches (MDF_ControlApplySet) are sources too, which the render parameters' view
    // picks (setRenderParams); the static mix uses those applied at load. The worlds' own settings
    // blocks aren't a source; the base is the engine's defaults.
    for (const LyN::K3D::SceneRenderParams& wm : scene.worldModifiers) {
        SettingsSource& src = add(wm.params);
        src.key = wm.objectKey;
        src.applied = wm.params.applied;
        if (!src.applied) scripted++;
    }

    volumeSources.assign(scene.renderParams.size(), -1);
    for (size_t i = 0; i < scene.renderParams.size(); ++i) {
        const LyN::K3D::SceneRenderParams& rp = scene.renderParams[i];
        if (!rp.params.hasBox) continue;
        if (!rp.params.applied) {
            scripted++;
            continue;
        }

        volumeSources[i] = i32(sources.size());
        SettingsSource& v = add(rp.params);
        v.volume = true;
        v.sceneIndex = u32(i);
        v.objectKey = rp.objectKey;
        v.worldToLocal = rp.transform.inverse();
        std::copy(rp.params.boxNear, rp.params.boxNear + 3, v.nearBox);
        std::copy(rp.params.boxFar, rp.params.boxFar + 3, v.farBox);
        volumes++;
    }

    LOG_INFO("renderer: render settings from %zu world modifiers and %zu volumes (%zu more wait for scripts)",
             sources.size() - volumes - scripted, volumes, scripted);
}

// The neutral block (mgr+0x4310, 0x6A8AB0): what an effect fades from or to when one side
// of a blend doesn't have it on.
ViewSettings Renderer::Impl::neutralSettings() {
    ViewSettings n;
    std::fill(n.bloomThreshold, n.bloomThreshold + 4, 1.0f);
    n.bloomWeight = n.bloomAlphaWeight = 0;
    n.bloomAspect = 1;
    n.bloomExtra.radius = 8;
    n.remanenceWeight = n.remanenceCap = n.remanenceScale = 0;  // 0x6ABFF0

    return n;
}

// 0x747600: a volume's weight at the camera. Per axis of the object's scaled space, 1 inside
// the inner box falling to 0 at the outer box; the smallest of the three.
f32 Renderer::Impl::volumeWeight(const SettingsSource& v, Gear::Vec3 p) {
    return LyN::K3D::RenderParamsManager::boxWeight(v.worldToLocal, v.nearBox, v.farBox, p);
}

// 0x6ACED0: the volumes of one group stacked by layer, highest first, each layer only
// covering what the ones above left. Returns the coverage; the weights become shares.
// (Without a session this is the renderer's; with one, the render parameters' update
// does it at the view's camera: k3d::RenderParamsManager::viewUpdate.)
f32 Renderer::Impl::layerWeights(std::vector<Weighted>& vols) {
    std::vector<LyN::K3D::RenderParamsManager::Stacked> stacked;
    for (size_t i = 0; i < vols.size(); ++i) stacked.push_back({u32(i), vols[i].src->layer, vols[i].w});
    const f32 coverage = LyN::K3D::RenderParamsManager::stackByLayer(stacked);
    std::vector<Weighted> ordered;
    for (const LyN::K3D::RenderParamsManager::Stacked& s : stacked) ordered.push_back({vols[s.tag].src, s.weight});
    vols = std::move(ordered);

    return coverage;
}

u32 Renderer::Impl::lerpBytes(u32 a, u32 b, f32 t) {
    u32 out = 0;
    for (int k = 0; k < 4; k++) {
        const f32 v = lerp(f32((a >> (8 * k)) & 0xFF), f32((b >> (8 * k)) & 0xFF), t);
        out |= u32(std::clamp(int(v + 0.5f), 0, 255)) << (8 * k);
    }

    return out;
}

// One group of `out` from `from` towards `to` by b (0x6A6940's per-group functions). An
// effect that's off on one side fades from or to the neutral values, and stays on until
// the blend is done.
void Renderer::Impl::blendGroup(u32 group, const ViewSettings& from, const ViewSettings& to, f32 b, ViewSettings& out,
                                const ViewSettings& neutral) {
    auto side = [&](const ViewSettings& v, u32 bit) -> const ViewSettings& { return (v.effects & bit) ? v : neutral; };
    auto effect = [&](u32 bit) {
        const bool on = b >= 1.0f ? (to.effects & bit) != 0 : ((from.effects | to.effects) & bit) != 0;
        out.effects = on ? (out.effects | bit) : (out.effects & ~bit);
    };

    const f32 bs = std::clamp(b, 0.0f, 1.0f);
    switch (group) {
        case Group::kAo:  // 0x6A6940, case 8: +0xC8..+0xD0 copied from the target at once, no fade
            out.ao = to.ao;
            out.aoContrast = to.aoContrast;
            break;
        case Group::kColours:  // 0x6AA330
            for (int i = 0; i < 3; i++) {
                out.ambient[i] = lerp(from.ambient[i], to.ambient[i], b);
                out.fillColor[i] = lerp(from.fillColor[i], to.fillColor[i], b);
                out.rimColor[i] = lerp(from.rimColor[i], to.rimColor[i], b);
            }

            out.lightFactor = lerp(from.lightFactor, to.lightFactor, b);
            out.envIntensity = lerp(from.envIntensity, to.envIntensity, b);
            for (int i = 0; i < 4; i++) out.precompGroups[i] = lerp(from.precompGroups[i], to.precompGroups[i], b);
            break;
        case Group::kFog: {  // 0x6AB320: the switch OR'ed until done; values fade from 0 on the side that's off
            out.fog.on = b >= 1.0f ? to.fog.on : (from.fog.on || to.fog.on);
            for (int k = 0; k < 3; k++) out.fog.color[k] = lerp(from.fog.color[k], to.fog.color[k], b);
            out.fog.density = lerp(from.fog.on ? from.fog.density : 0.0f, to.fog.on ? to.fog.density : 0.0f, b);
            out.fog.maxFog = lerp(from.fog.on ? from.fog.maxFog : 0.0f, to.fog.on ? to.fog.maxFog : 0.0f, b);
            out.fog.smog = b >= 1.0f ? to.fog.smog : (from.fog.smog || to.fog.smog);
            out.fog.smogDensity = lerp(from.fog.smogDensity, to.fog.smogDensity, b);
            out.fog.smogPower = lerp(from.fog.smogPower, to.fog.smogPower, b);

            break;
        }
        case Group::kBloom: {  // 0x487A60: switches OR'ed, values lerped
            const ViewSettings &f = side(from, 0x1), &t = side(to, 0x1);
            for (int i = 0; i < 4; i++) out.bloomThreshold[i] = lerp(f.bloomThreshold[i], t.bloomThreshold[i], b);
            out.bloomWeight = lerp(f.bloomWeight, t.bloomWeight, b);
            out.bloomAlphaWeight = lerp(f.bloomAlphaWeight, t.bloomAlphaWeight, b);
            out.bloomAspect = lerp(f.bloomAspect, t.bloomAspect, b);
            const ViewSettings::BloomExtra &fe = f.bloomExtra, &te = t.bloomExtra;
            ViewSettings::BloomExtra& oe = out.bloomExtra;
            oe.radius = lerp(fe.radius, te.radius, b);
            oe.feedback = b >= 1.0f ? te.feedback : (fe.feedback || te.feedback);
            oe.feedbackFactor = lerp(fe.feedbackFactor, te.feedbackFactor, b);
            oe.depthFog = b >= 1.0f ? te.depthFog : (fe.depthFog || te.depthFog);
            oe.fogBloomRange = lerpBytes(fe.fogBloomRange, te.fogBloomRange, b);
            oe.fogColorLow = lerpBytes(fe.fogColorLow, te.fogColorLow, b);
            oe.fogColorHigh = lerpBytes(fe.fogColorHigh, te.fogColorHigh, b);
            oe.fogSaturation = lerp(fe.fogSaturation, te.fogSaturation, b);
            oe.mergeScale = lerp(fe.mergeScale, te.mergeScale, b);
            oe.fogDensity = lerp(fe.fogDensity, te.fogDensity, b);
            oe.fogDepth[0] = lerp(fe.fogDepth[0], te.fogDepth[0], b);
            oe.fogDepth[1] = lerp(fe.fogDepth[1], te.fogDepth[1], b);
            oe.fogStrength = lerp(fe.fogStrength, te.fogStrength, b);
            oe.fogFade = lerp(fe.fogFade, te.fogFade, b);
            effect(0x1);

            break;
        }
        case Group::kDof: {  // 0x6A8D70
            const ViewSettings &f = side(from, 0x4), &t = side(to, 0x4);
            for (int i = 0; i < 2; i++) {
                out.dof.nearRamp[i] = lerp(f.dof.nearRamp[i], t.dof.nearRamp[i], b);
                out.dof.farRamp[i] = lerp(f.dof.farRamp[i], t.dof.farRamp[i], b);
            }

            out.dof.blurSpread = lerp(f.dof.blurSpread, t.dof.blurSpread, b);
            out.dof.border = lerp(f.dof.border, t.dof.border, b);
            effect(0x4);
            break;
        }
        case Group::kZoomBlur: {  // 0x6A5160 -> 0x6A96E0
            const ViewSettings &f = side(from, 0x100), &t = side(to, 0x100);
            for (int i = 0; i < 4; ++i) out.zoomBlur[i] = lerp(f.zoomBlur[i], t.zoomBlur[i], b);
            effect(0x100);
            break;
        }
        case Group::kGrade: {  // 0x487E20 + the LUT builder 0x51F140
            const ViewSettings &f = side(from, 0x10), &t = side(to, 0x10);
            out.saturation = lerp(f.saturation, t.saturation, b);
            out.remapMaskDefault = lerp(f.remapMaskDefault, t.remapMaskDefault, b);  // 0x487E20: +0x128
            out.remap = b >= 1.0f ? t.remap : (f.remap || t.remap);
            out.remapCurves = t.remapCurves;

            // 16 samples per channel: y = lerp(from_c(x), to_c(x), b), then the masters the
            // same way, stored as 8-bit texels.
            for (int c = 0; c < 3; c++) {
                for (int i = 0; i < 16; i++) {
                    const f32 x = f32(i) * 0.06666667f;
                    const f32 y = lerp(f.remapCurves.eval(c, x), t.remapCurves.eval(c, x), b);
                    f32 m = std::fabs(lerp(f.remapCurves.eval(3, y), t.remapCurves.eval(3, y), b));

                    m = std::clamp(m, 0.0f, 1.0f);
                    out.remapLut[i][c] = f32(int(m * 255.0f + 0.5f)) / 255.0f;
                }
            }

            effect(0x10);
            break;
        }
        case Group::kNoise: {  // 0x6A9110
            const ViewSettings &f = side(from, 0x20), &t = side(to, 0x20);
            out.noise = lerp(f.noise, t.noise, bs);
            effect(0x20);
            break;
        }
        case Group::kAntiAliasing:  // instant
            out.aa = to.aa;
            out.effects = to.aa.enabled ? (out.effects | 0x2) : (out.effects & ~0x2u);
            break;
        case Group::kCamera:  // instant: the ten fields +0xD4..+0xF8 copied
            out.camera = to.camera;
            break;

        // 0x6A5010: the effect off on both sides, nothing runs (the output keeps its old texture); else 0x6A94F0
        case Group::kVignette: {
            const ViewSettings &f = side(from, 0x4000), &t = side(to, 0x4000);
            const bool blends = ((from.effects | to.effects) & 0x4000) != 0;
            if (blends) {
                // 0x6A94F0: the new texture is the target's, the old one the outgoing side's while the two differ (else the
                // output's own, kept from the last blend: `from` here is that output, copied at the switch), and the factor
                // is the group's, unclamped; the strength, centre and width go by the clamped one
                if (f.vignetteKey != t.vignetteKey) {
                    out.vignetteOld = f.vignette;
                    out.vignetteOldKey = f.vignetteKey;
                } else {
                    out.vignetteOld = from.vignetteOld;
                    out.vignetteOldKey = from.vignetteOldKey;
                }

                out.vignette = t.vignette;
                out.vignetteKey = t.vignetteKey;
                out.vignetteBlend = b;
                out.vignetteStrength = lerp(f.vignetteStrength, t.vignetteStrength, bs);
                out.vignetteCenter = lerp(f.vignetteCenter, t.vignetteCenter, bs);
                out.vignetteWidth = lerp(f.vignetteWidth, t.vignetteWidth, bs);
                if (b >= 1.0f) {  // the blend is done (0x6A5010 calls 0x6A8950): the target's, the old texture let go
                    out.vignetteOld = nil;
                    out.vignetteOldKey = 0;
                    out.vignetteBlend = 1.0f;
                    out.vignetteStrength = t.vignetteStrength;
                    out.vignetteCenter = t.vignetteCenter;
                    out.vignetteWidth = t.vignetteWidth;
                }
            } else {
                out.vignette = nil;
                out.vignetteKey = 0;
                out.vignetteOld = from.vignetteOld;
                out.vignetteOldKey = from.vignetteOldKey;
            }

            effect(0x4000);
            break;
        }
        case Group::kRemanence: {  // 0x6A4C50 -> 0x6A9260: weight, cap and scale lerped (the factor unclamped)
            const ViewSettings &f = side(from, 0x40), &t = side(to, 0x40);
            out.remanenceWeight = lerp(f.remanenceWeight, t.remanenceWeight, b);
            out.remanenceCap = lerp(f.remanenceCap, t.remanenceCap, b);
            out.remanenceScale = lerp(f.remanenceScale, t.remanenceScale, b);
            effect(0x40);

            break;
        }
        case Group::kFullscreenColor: {  // 0x487FB0: a side without it has the other's colour, alpha 0
            f32 fc[4], tc[4];
            std::copy(from.fullscreenRgba, from.fullscreenRgba + 4, fc);
            std::copy(to.fullscreenRgba, to.fullscreenRgba + 4, tc);
            if (!(from.effects & 0x8000)) std::copy(tc, tc + 3, fc), fc[3] = 0;
            if (!(to.effects & 0x8000)) std::copy(fc, fc + 3, tc), tc[3] = 0;

            // 0x487FB0: the flags OR'ed, the mask default (+0x2EC) lerped; the colour's side-without rule is above
            out.fullscreenFlags = from.fullscreenFlags | to.fullscreenFlags;
            out.fullscreenMaskDefault = lerp(from.fullscreenMaskDefault, to.fullscreenMaskDefault, b);

            // ... packed back into +0x2E8 (0xB60370: each channel x 255 rounded, 1 and over 255, 0 and under 0)
            out.fullscreenColor = 0;
            for (int k = 0; k < 4; k++) {
                out.fullscreenRgba[k] = lerp(fc[k], tc[k], b);
                const f32 c = out.fullscreenRgba[k];
                const u32 byte = c >= 1.0f ? 0xFFu : c > 0.0f ? u32(c * 255.0f + 0.5f) & 0xFFu : 0u;
                out.fullscreenColor |= byte << (8 * k);
            }

            effect(0x8000);
            break;
        }
        case Group::kChromatic: {  // 0x487DF0
            const ViewSettings &f = side(from, 0x10000), &t = side(to, 0x10000);
            out.chromaticAberration = lerp(f.chromaticAberration, t.chromaticAberration, b);
            effect(0x10000);
            break;
        }
        case Group::kBorder:  // 0x489070: the switches OR'ed, the size and the colour lerped
            out.border.enabled = from.border.enabled | to.border.enabled;
            out.border.size = lerp(from.border.size, to.border.size, b);
            for (int k = 0; k < 4; k++) out.border.rgba[k] = lerp(from.border.rgba[k], to.border.rgba[k], b);
            break;
        case Group::kRefraction:  // 0x6A4B10: the flags switch to the incoming side's at once
            out.refractionFlags = side(to, 0x8).refractionFlags;
            effect(0x8);
            break;
        default:
            break;
    }
}

// The volumes' composite for one group (0x6AC490): colours, bloom and the grade are the
// share-weighted sums of the volumes (bloom and grade only from volumes that have them on);
// any other group a volume claims comes out neutral and off.
void Renderer::Impl::compositeGroup(u32 group, const std::vector<Weighted>& vols, ViewSettings& c) {
    switch (group) {
        case Group::kColours:
            std::fill(c.ambient, c.ambient + 3, 0.0f);
            std::fill(c.rimColor, c.rimColor + 3, 0.0f);
            std::fill(c.fillColor, c.fillColor + 3, 0.0f);
            c.lightFactor = c.envIntensity = 0;
            std::fill(c.precompGroups, c.precompGroups + 4, 0.0f);
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                for (int i = 0; i < 3; i++) {
                    c.ambient[i] += v.w * s.ambient[i];
                    c.fillColor[i] += v.w * s.fillColor[i];
                    c.rimColor[i] += v.w * s.rimColor[i];
                }

                c.lightFactor += v.w * s.lightFactor;
                c.envIntensity += v.w * s.envIntensity;
                for (int i = 0; i < 4; i++) c.precompGroups[i] += v.w * s.precompGroups[i];  // 0x6A98B0
            }

            break;
        case Group::kFog:  // 0x6AADC0
            c.fog = {};
            std::fill(c.fog.color, c.fog.color + 3, 0.0f);
            c.fog.smog = false;
            c.fog.smogDensity = c.fog.smogPower = 0;
            for (const Weighted& v : vols) {
                const ViewSettings::Fog& f = v.src->settings.fog;
                c.fog.on |= f.on;
                c.fog.smog |= f.smog;
                c.fog.smogDensity += v.w * f.smogDensity;
                c.fog.smogPower += v.w * f.smogPower;
                for (int k = 0; k < 3; k++) c.fog.color[k] += v.w * f.color[k];
                if (f.on) {
                    c.fog.density += v.w * f.density;
                    c.fog.maxFog += v.w * f.maxFog;
                }
            }

            break;
        case Group::kBloom: {
            ViewSettings z;  // the composite starts from zeros (0x48A7A0)
            std::fill(z.bloomThreshold, z.bloomThreshold + 4, 0.0f);
            z.bloomWeight = z.bloomAlphaWeight = z.bloomAspect = 0;
            z.bloomExtra = {};
            z.bloomExtra.radius = z.bloomExtra.feedbackFactor = 0;
            z.bloomExtra.fogSaturation = z.bloomExtra.mergeScale = z.bloomExtra.fogDensity = z.bloomExtra.fogStrength =
                0;
            z.bloomExtra.fogDepth[0] = z.bloomExtra.fogDepth[1] = 0;
            f32 range[3] = {}, low[3] = {}, high[3] = {};
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                if (!(s.effects & 0x1)) continue;
                z.effects |= 0x1;
                for (int i = 0; i < 4; i++) z.bloomThreshold[i] += v.w * s.bloomThreshold[i];
                z.bloomWeight += v.w * s.bloomWeight;
                z.bloomAlphaWeight += v.w * s.bloomAlphaWeight;
                z.bloomAspect += v.w * s.bloomAspect;
                const ViewSettings::BloomExtra& e = s.bloomExtra;
                ViewSettings::BloomExtra& o = z.bloomExtra;
                o.radius += v.w * e.radius;
                o.feedback |= e.feedback;
                o.feedbackFactor += v.w * e.feedbackFactor;
                o.depthFog |= e.depthFog;
                for (int k = 0; k < 3; k++) {
                    range[k] += v.w * f32((e.fogBloomRange >> (8 * k)) & 0xFF);
                    low[k] += v.w * f32((e.fogColorLow >> (8 * k)) & 0xFF);
                    high[k] += v.w * f32((e.fogColorHigh >> (8 * k)) & 0xFF);
                }

                o.fogSaturation += v.w * e.fogSaturation;
                o.mergeScale += v.w * e.mergeScale;
                o.fogDensity += v.w * e.fogDensity;
                o.fogDepth[0] += v.w * e.fogDepth[0];
                o.fogDepth[1] += v.w * e.fogDepth[1];
                o.fogStrength += v.w * e.fogStrength;
                o.fogFade += v.w * e.fogFade;
            }

            auto pack = [](const f32 v[3]) {
                u32 out = 0;
                for (int k = 0; k < 3; k++) out |= u32(std::clamp(int(v[k] + 0.5f), 0, 255)) << (8 * k);
                return out;
            };

            z.bloomExtra.fogBloomRange = pack(range);
            z.bloomExtra.fogColorLow = pack(low);
            z.bloomExtra.fogColorHigh = pack(high);
            std::copy(z.bloomThreshold, z.bloomThreshold + 4, c.bloomThreshold);
            c.bloomWeight = z.bloomWeight;
            c.bloomAlphaWeight = z.bloomAlphaWeight;
            c.bloomAspect = z.bloomAspect;
            c.bloomExtra = z.bloomExtra;
            c.effects = (c.effects & ~0x1u) | (z.effects & 0x1);

            break;
        }
        case Group::kGrade: {
            ViewSettings::RemapCurves r;
            r.sampled = true;
            f32 sat = 0;
            bool any = false;
            for (const Weighted& v : vols) {
                const ViewSettings& s = v.src->settings;
                if (!(s.effects & 0x10)) continue;
                any = true;
                sat += v.w * s.saturation;
                for (int k = 0; k < 4; k++)
                    for (int i = 0; i < 16; i++) r.samples[k][i] += v.w * s.remapCurves.eval(k, f32(i) / 15.0f);
            }

            c.remapCurves = r;
            c.saturation = sat;
            c.remap = any;
            c.effects = any ? (c.effects | 0x10) : (c.effects & ~0x10u);

            break;
        }
        default: {  // claimed with the neutral values, effect off
            static const u32 effectOf[][2] = {{Group::kZoomBlur, 0x100},    {Group::kDof, 0x4},
                                              {Group::kNoise, 0x20},        {Group::kRemanence, 0x40},
                                              {Group::kVignette, 0x4000},   {Group::kFullscreenColor, 0x8000},
                                              {Group::kChromatic, 0x10000}, {Group::kRefraction, 0x8}};
            const ViewSettings n = neutralSettings();

            blendGroup(group, n, n, 1.0f, c, n);
            for (const auto& e : effectOf)
                if (e[0] == group) c.effects &= ~e[1];
            if (group == Group::kAntiAliasing) c.aa.enabled = false, c.effects &= ~0x2u;

            break;
        }
    }
}

// The groups the engine resolves, in the order 0x6A6940's blend loop walks them (bit 0 to 29)
static const u32 kResolvedGroups[] = {
    Group::kColours,         Group::kFog,       Group::kAo,           Group::kCamera,
    Group::kBloom,           Group::kDof,       Group::kRemanence,    Group::kZoomBlur,
    Group::kGrade,           Group::kNoise,     Group::kAntiAliasing, Group::kVignette,
    Group::kFullscreenColor, Group::kChromatic, Group::kRefraction,   Group::kBorder};

// A group's values for a block, as a blend's side: a world modifier's settings (the neutral values when it doesn't
// have the group), the volumes' composite built from the shares it had (0x6AC490), or the defaults
ViewSettings Renderer::Impl::blockSettings(u32 key, const std::vector<LyN::K3D::RenderParamsManager::Share>& shares,
                                           u32 group, const ViewSettings& base, const ViewSettings& neutral) {
    if (key == LyN::K3D::RenderParamsManager::kCompositeKey) {
        const int g = std::countr_zero(group);
        std::vector<Weighted> vols;
        for (const LyN::K3D::RenderParamsManager::Share& share : shares) {
            if (share.group != g || share.volume >= volumeSources.size() || volumeSources[share.volume] < 0) continue;
            vols.push_back({&sources[size_t(volumeSources[share.volume])], share.share});
        }

        ViewSettings composite = neutral;
        compositeGroup(group, vols, composite);
        return composite;
    }

    if (key) {
        for (const SettingsSource& src : sources)
            if (!src.volume && src.key == key) return (src.groups & group) ? src.settings : neutral;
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
void Renderer::Impl::settingsFromFades(ViewSettings& s, f32* coverage, int* winnerPriority) {
    const ViewSettings base;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    const ViewSettings neutral = neutralSettings();
    const LyN::K3D::RenderParamsManager::Composite& composite = renderParams.composite;

    for (u32 group : kResolvedGroups) {
        const int g = std::countr_zero(group);
        const LyN::K3D::RenderParamsManager::Fade& f = renderParams.fades[g];
        const bool volumes = f.to == LyN::K3D::RenderParamsManager::kCompositeKey;
        const f32 toStrength = volumes ? composite.strength[g] : 1.0f;  // +0x24 + g * 4
        const ViewSettings from = originSettings(f.origin.get(), group, base, neutral);
        const ViewSettings to = blockSettings(f.to, composite.shares, group, base, neutral);
        const f32 b = LyN::K3D::RenderParamsManager::blendFactor(renderParams.now, f, toStrength);

        blendGroup(group, from, to, b, s, neutral);
        if (group == Group::kBloom) s.bloomBlend = b;  // 0x487A60: this+0xB0 = t x lerp(from strength, to strength, t)
        winnerPriority[g] = renderParams.priority[g];
        coverage[g] = volumes ? toStrength : 0.0f;
    }
}

// Without a session (a --wog view, --map): per group the highest-priority world modifier applied at load, with the
// volumes' composite, weighted here at the camera `p`, blended over it by its coverage when the composite's
// priority is at least as high; no block switches, so there are no cross-fades.
void Renderer::Impl::settingsFromSources(Gear::Vec3 p, ViewSettings& s, f32* coverage, int* winnerPriority) {
    const ViewSettings base;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    const ViewSettings neutral = neutralSettings();

    std::vector<Weighted> active;
    for (const SettingsSource& src : sources) {
        if (!src.volume) continue;
        const f32 w = volumeWeight(src, p);
        if (w > 0) active.push_back({&src, w});
    }

    // The composite's priority: the highest of the volumes feeding colours, fog, bloom or grade.
    int compositePriority = -1;
    for (const Weighted& v : active) {
        if (v.src->groups & (Group::kColours | 0x4 | Group::kBloom | Group::kGrade))
            compositePriority = std::max(compositePriority, int(v.src->priority));
    }

    // The views the composite shows in (0x6AC490, group bit 0): from its reset 0xFF (0x48A7A0); with
    // a volume claiming the group, its groups take bit 0 and each of them with a share and a layer
    // above the composite's +4 (0 through the group: that branch never raises it) gives its viewports
    // byte, so the last in the stacked order. The view's update (0x6A6940) leaves a block out of every
    // group when that byte lacks the view's bit: the F1 volumes' composite never reaches the minimap's
    // picture in picture (view 1)
    bool compositeSeen = true;
    {
        std::vector<Weighted> vols0;
        for (const Weighted& v : active)
            if (v.src->groups & 1) vols0.push_back(v);
        if (!vols0.empty()) {
            layerWeights(vols0);
            u8 viewports = 0xFF;
            for (const Weighted& v : vols0)
                if (0 < v.src->layer && 0.0f < v.w) viewports = v.src->viewports;
            compositeSeen = (viewports >> (viewIndex & 7)) & 1;
        }
    }

    for (u32 group : kResolvedGroups) {
        const int g = std::countr_zero(group);
        int priority = 0;
        const ViewSettings* winner = &base;

        for (const SettingsSource& src : sources) {
            if (!src.volume && src.applied && (src.groups & group) && src.priority >= priority) {
                winner = &src.settings;
                priority = src.priority;
            }
        }

        std::vector<Weighted> vols;
        for (const Weighted& v : active)
            if (compositeSeen && (v.src->groups & group)) vols.push_back(v);
        f32 c = vols.empty() ? 0.0f : layerWeights(vols);
        if (c > 0 && compositePriority >= priority) {
            ViewSettings composite = neutral;
            compositeGroup(group, vols, composite);
            blendGroup(group, *winner, composite, c, s, neutral);
            winnerPriority[g] = compositePriority;
            if (group == Group::kBloom) s.bloomBlend = c;  // the composite's strength is its coverage, its fade 0
        } else {
            blendGroup(group, *winner, *winner, 1.0f, s, neutral);
            winnerPriority[g] = priority;
            c = 0;
            if (group == Group::kBloom) s.bloomBlend = 1;  // no cross-fade without a session
        }

        coverage[g] = c;
    }
}

// The settings of the view being drawn at its camera `p`: with a session, the render parameters' update's choice of
// block per group and their cross-fades (settingsFromFades); without, the static mix (settingsFromSources)
ViewSettings Renderer::Impl::settingsAt(Gear::Vec3 p) {
    ViewSettings s;  // the engine's defaults (mgr+0x4A70), priority 0, every group
    f32 coverage[32] = {};
    int winnerPriority[32] = {};

    if (renderParams.updated)
        settingsFromFades(s, coverage, winnerPriority);
    else
        settingsFromSources(p, s, coverage, winnerPriority);

    if (const char* f = Gear::switchGet("ZD_FOG")) {  // debug: force fog "density,max"
        s.fog.on = true;
        std::sscanf(f, "%f,%f", &s.fog.density, &s.fog.maxFog);
    }

    if (const char* f = Gear::switchGet("ZD_FORCE_REFRACTION")) {  // debug: refraction on, with these flags
        s.effects |= 0x8;
        s.refractionFlags = u32(std::strtoul(f, nullptr, 0));
    }

    // debug: the fullscreen colour "r,g,b,a[,mask default]" in 0..255
    if (const char* f = Gear::switchGet("ZD_FORCE_FULLSCREEN_COLOR")) {
        f32 c[5] = {0, 0, 0, 174, 255};
        std::sscanf(f, "%f,%f,%f,%f,%f", &c[0], &c[1], &c[2], &c[3], &c[4]);
        s.effects |= 0x8000;
        s.fullscreenColor = 0;
        for (int k = 0; k < 4; k++) {
            s.fullscreenRgba[k] = c[k] / 255.0f;
            s.fullscreenColor |= u32(std::clamp(int(c[k] + 0.5f), 0, 255)) << (8 * k);
        }

        s.fullscreenMaskDefault = c[4] / 255.0f;
        s.fullscreenFlags = 1;
    }

    if (const char* f = Gear::switchGet("ZD_FORCE_AO")) {  // debug: the AO switch on, with this contrast
        s.ao = true;
        s.aoContrast = f32(std::atof(f));
    }

    if (Gear::switchGet("ZD_LOG_VIEW")) {
        // The render parameters' groups still cross-fading (setRenderParams)
        for (u32 g = 0; renderParams.updated && g < LyN::K3D::RenderParamsManager::kGroups; ++g) {
            const LyN::K3D::RenderParamsManager::Fade& f = renderParams.fades[g];
            const f32 t = f.duration > 0 ? (renderParams.now - f.start) / f.duration : 1.0f;
            if (t < 1.0f)
                LOG_INFO("view settings: group %#x fading %08X -> %08X, %.2f of %.2f s", 1u << g, f.from, f.to,
                         renderParams.now - f.start, f.duration);
        }

        auto info = [&](u32 group) {
            const int g = std::countr_zero(group);
            return Gear::format("%d%s", winnerPriority[g],
                                coverage[g] > 0 ? Gear::format(" (volumes %.2f)", coverage[g]).c_str() : "");
        };

        LOG_INFO(
            "view settings: effects %05X; priorities colours %s, bloom %s, grade %s, noise %s, vignette %s, "
            "chromatic %s, AA %s, refraction %s (flags %X); bloom threshold %.2f %.2f %.2f %.2f weight %.2f radius %.1f, depth fog %s "
            "(bloom x%.2f); saturation %.2f; chromatic %.2f; light factor %.2f, precomputed %.2f %.2f %.2f %.2f; fog %s (density %.0f, max %.2f), colour %.2f %.2f %.2f; smog %s (density %.1f, power %.2f); "
            "camera %s: clip %.3f..%.0f, object distance %.0f, distance scale %.0f%%",
            s.effects, info(Group::kColours).c_str(), info(Group::kBloom).c_str(), info(Group::kGrade).c_str(),
            info(Group::kNoise).c_str(), info(Group::kVignette).c_str(), info(Group::kChromatic).c_str(),
            info(Group::kAntiAliasing).c_str(), info(Group::kRefraction).c_str(), s.refractionFlags,
            s.bloomThreshold[0], s.bloomThreshold[1], s.bloomThreshold[2], s.bloomThreshold[3], s.bloomWeight,
            s.bloomExtra.radius, s.bloomExtra.depthFog ? "on" : "off", s.bloomExtra.mergeScale, s.saturation,
            s.chromaticAberration, s.lightFactor, s.precompGroups[0], s.precompGroups[1], s.precompGroups[2],
            s.precompGroups[3], s.fog.on ? "on" : "off", s.fog.density, s.fog.maxFog, s.fog.color[0], s.fog.color[1],
            s.fog.color[2], s.fog.smog ? "on" : "off", s.fog.smogDensity, s.fog.smogPower, info(Group::kCamera).c_str(),
            s.camera.near, s.camera.far, s.camera.objectDistance, s.camera.distanceScale);
        LOG_INFO("view AO: %s, contrast %.3f, group 0x8 priority %s", s.ao ? "on" : "off", s.aoContrast,
                 info(Group::kAo).c_str());
        auto textureName = [&](u32 key) { return key && assets ? assets->library().nameOf(key) : std::string("-"); };
        LOG_INFO(
            "view vignette: %s (strength %.3f, centre %.3f, width %.3f) old %s blend %.3f; remanence %s weight %.3f cap %.3f scale %.3f",
            (s.effects & 0x4000) ? textureName(s.vignetteKey).c_str() : "off", s.vignetteStrength, s.vignetteCenter,
            s.vignetteWidth, textureName(s.vignetteOldKey).c_str(), s.vignetteBlend, (s.effects & 0x40) ? "on" : "off",
            s.remanenceWeight, s.remanenceCap, s.remanenceScale);
    }

    return s;
}

}  // namespace Host::Render
