#pragma once

// The render settings resolved for a view (ViewSettings.cpp): the effect parameters the renderer reads each frame (the
// ambient light, fog, bloom, depth of field, colour remap, vignette, remanence, anti-aliasing, camera planes, the
// cinematics' border...), the sources they are blended from (a world modifier or a render-parameter volume) and the
// parameter groups (wor::RenderSettings::groups) the engine resolves. Every field carries the offset of the settings
// block it mirrors; docs/formats/postprocess.md specifies them.

#include "Render/MetalForPlainCpp.h"

#include <algorithm>
#include <memory>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/Curve.h"
#include "Render/Constants/GpuTypes.h"
#include "World/World.h"

namespace Host::Render {
namespace detail {

constexpr u32 kWiiUVignetteStandIn = 0x68061C0F;  // vignette_DA.tex (RDP_FrontGates), the game's one non-blank vignette

// The bloom's depth fog colours and range are four packed bytes: all 255 until a settings block says otherwise
constexpr u32 kFogBytesAllFull = 0xFFFFFFFF;

// Render settings resolved for the view: the effect parameters the renderer uses.
struct ViewSettings {
    f32 ambient[3] = {};
    f32 fillColor[3] = {};  // +0x9C: what the background shows (FillHole, 0x4BCA80)
    f32 rimColor[3] = {1, 1, 1};
    f32 lightFactor = 1;
    f32 precompGroups[4] = {1, 1, 1, 1};  // +0xB0..+0xBC: the precomputed light's factor per group
    f32 envIntensity = 1;
    bool ao = false;  // group 0x8, settings +0xC8
    f32 aoContrast = 0.55f;  // settings +0xCC
    f32 exposure = kMiddleGray;
    f32 saturation = 1;
    f32 noise = 0;
    bool remap = false;  // a curve is set (0x51FA10)

    // The colour remap curves: red, green, blue, then a master curve. A settings block has its
    // own curves; the volumes' composite has 16-point linear curves (0x488B30).
    struct RemapCurves {
        static constexpr int kCurveCount = 4;  // red, green, blue, master
        static constexpr int kSampleCount = 16;  // the composite's linear curve points

        std::shared_ptr<const LyN::K3D::Curve> exact[kCurveCount];
        bool sampled = false;
        f32 samples[kCurveCount][kSampleCount] = {};

        f32 eval(int k, f32 x) const {
            if (sampled) {
                const f32 t = std::clamp(x, 0.0f, 1.0f) * f32(kSampleCount - 1);
                const int i = std::min(int(t), kSampleCount - 2);
                return samples[k][i] + (samples[k][i + 1] - samples[k][i]) * (t - f32(i));
            }

            return exact[k] ? exact[k]->evaluate(x) : x;
        }
    } remapCurves;

    f32 remapLut[kRemapSteps][3] = {};
    id<MTLTexture> vignette = nil;  // f4_VignettingParams: y = 1/2w, z = -(c - w)/2w, w = strength

    // The vignette's old texture and the blend factor between the two (the post object's +0x2D0 and +0x2D4: 0x6A94F0
    // keeps the outgoing block's texture while the textures differ, and the factor it blends with, unclamped; 0x6A8950
    // clears them when the blend is done)
    id<MTLTexture> vignetteOld = nil;
    u32 vignetteKey = 0;  // the two textures' files (0: none), which say whether they differ
    u32 vignetteOldKey = 0;
    f32 vignetteBlend = 1;

    // Remanence (slot 6, group 0x1000): +0x190 the alpha weight, +0x194 the cap of the blend factor, +0x198 the colour
    // scale; the defaults block's (0x487390), the neutral block's all 0 (0x6ABFF0)
    f32 remanenceWeight = 0.25f;
    f32 remanenceCap = 0.1f;
    f32 remanenceScale = 1;
    f32 zoomBlur[4] = {0.5f, 0.5f, 0, 0};
    f32 vignetteStrength = 0;
    f32 vignetteCenter = 0.5f;
    f32 vignetteWidth = 0.5f;
    f32 bloomThreshold[4] = {0.75f, 0.75f, 0.75f, 0.65f};
    f32 bloomWeight = 1;
    f32 bloomAlphaWeight = 1;
    f32 bloomAspect = 1;

    // The bloom group's blend factor the view's block keeps at +0x2D0 (0x487A60 writes it: `this+0xB0 = factor`, `this`
    // being the output block + 0x220): t x lerp(from strength, to strength, t) of the group's last blend (0x6A6940
    // case 0x80), 1 for a world modifier that has been showing, t in a timed cross-fade, the coverage for the volumes'
    // composite. The LDR bloom pass multiplies by its fourth power (0x4CB390; AmbientOcclusionBloom.mm)
    f32 bloomBlend = 1;
    u32 effects = 0;  // PostProcessSettings::effects
    f32 chromaticAberration = 0;  // +0x2F4

    // The rest of the bloom group: blur radius, feedback, depth fog (postprocess.md, Bloom).
    struct BloomExtra {
        f32 radius = 6;  // +0x90
        bool feedback = false;  // +0x14
        f32 feedbackFactor = 0.75f;  // +0x5C
        bool depthFog = false;  // +0x24
        u32 fogBloomRange = kFogBytesAllFull;
        u32 fogColorLow = 0;
        u32 fogColorHigh = kFogBytesAllFull;
        f32 fogSaturation = 1;
        f32 mergeScale = 1;
        f32 fogDensity = 1;
        f32 fogDepth[2] = {4, 50};
        f32 fogStrength = 1;
        f32 fogFade = 0;  // +0xD8: 1 with depth fog on, faded by the cross-fade
    } bloomExtra;

    struct Dof {
        f32 nearRamp[2] = {0.5f, 2};
        f32 farRamp[2] = {40, 50};
        f32 blurSpread = 2;
        f32 border = 4;
    } dof;

    LyN::World::RenderSettings::AntiAliasing aa;  // group 0x40

    struct Fog {  // group 0x4 (0x47A650)
        u32 flags = LyN::World::RenderDefaults::kFogFlagSmog;  // +0xFC: the word the group blend and composite carry
        bool on = false;  // flags & 1
        f32 color[3] = {0.5f, 0.5f, 0.5f};
        f32 density = 0;
        f32 maxFog = 0;
        bool smog = true;  // flag 0x20 without the debug flag 0x40000000
        f32 smogDensity = 10;
        f32 smogPower = 1;  // +0x110, +0x114 (blended and summed like the fog's values: 0x6AB320, 0x6AADC0)
    } fog;

    // The effects' mask defaults, which the PostProcessMask texture is cleared to (PostProcessing.mm), and the
    // fullscreen colour's flags (bit 2: it ignores the mask)
    f32 remapMaskDefault = 0;  // +0x128 (group 0x400; 0x487E20 lerps it); the block's default is zeroed [I]
    f32 boxBlurMaskDefault = 1;  // +0x1E8 (the settings' default 1, 0x487390): the box blur isn't drawn
    f32 fullscreenMaskDefault = 0;  // +0x2EC (group 0x8000000; 0x487FB0 lerps it)
    u32 fullscreenFlags = 1;  // +0x2E4 (0x487FB0 ORs the two sides')
    u32 fullscreenColor = 0;  // +0x2E8, bytes R, G, B, A (group 0x8000000)
    f32 fullscreenRgba[4] = {};  // the same as floats, as the cross-fade blends it

    // The camera block (group 0x10, copied whole from the group's winner, 0x6A6940): the clip
    // planes, the view's object distance (+0x358) and the objects' distance scale (+0x2F0).
    LyN::World::RenderSettings::Camera camera;
    u32 refractionFlags = 0;  // +0x16C (group 0x200): 2 REFRACTION_MASK, 8 half size

    // The border (group 0x20000000, settings +0x748..+0x750): the cinematics' bars, drawn over the
    // view's finished image (encodeBorder)
    struct Border {
        u32 enabled = 0;  // +0x748: the two sides' OR'ed
        f32 size = 0;  // +0x74C: per cent of the height, each bar
        f32 rgba[4] = {};  // +0x750 as floats (0xB607D0), as the cross-fade blends it
    } border;
};

// A settings source shows in every view until its groups restrict the viewports (SettingsSource::viewports)
constexpr u8 kSettingsAllViewports = 0xFF;

// One source of render settings: a world modifier (global) or a render-parameter volume
// (weighted by where the camera is in its boxes).
struct SettingsSource {
    ViewSettings settings;
    u32 key = 0;  // a world modifier's render-parameter file (k3d::RenderParamsManager::Block::key)
    bool applied = true;  // applied at load (the header's flag 1)
    u8 priority = 0;
    u8 layer = 0;  // volumes stack by layer (+4)
    u8 viewports = kSettingsAllViewports;  // the views it shows in when its groups have bit 0 (+2)
    u32 groups = 0;  // wor::RenderSettings::groups
    bool volume = false;
    u32 objectKey = 0;  // volumes: the object whose render-parameter modifier it is (setObjectPlacements)

    // volumes: the place of its block in k3d::Scene::renderParams (k3d::RenderParamsManager::Volume)
    u32 sceneIndex = 0;
    Gear::Mat4 worldToLocal;  // volumes: the object's inverse transform (the boxes are in its scaled space)
    f32 nearBox[3] = {};
    f32 farBox[3] = {};
};

// Parameter groups (wor::RenderSettings::groups) the engine resolves.
namespace Group {
constexpr u32 kColours = 0x2;  // ambient, light factor, environment intensity, rim colour
constexpr u32 kFog = 0x4;
constexpr u32 kAo = 0x8;  // separate from material RGBAO maps
constexpr u32 kCamera = 0x10;  // clip planes and object distances (+0xD4..+0xF8)
constexpr u32 kBloom = 0x80;  // also the depth fog, radius and feedback
constexpr u32 kDof = 0x100;
constexpr u32 kRemanence = 0x1000;  // effect bit 0x40
constexpr u32 kZoomBlur = 0x4000;
constexpr u32 kRefraction = 0x200;  // effect bit 0x8 and the flags +0x16C
constexpr u32 kAntiAliasing = 0x40;  // enables slot 1 from settings +0x1DC, not the mask bit
constexpr u32 kFullscreenColor = 0x8000000;
constexpr u32 kGrade = 0x400;  // colour remap + saturation
constexpr u32 kNoise = 0x800;
constexpr u32 kVignette = 0x4000000;
constexpr u32 kChromatic = 0x10000000;
constexpr u32 kBorder = 0x20000000;  // the cinematics' bars (settings +0x748)
}  // namespace Group

}  // namespace detail
}  // namespace Host::Render
