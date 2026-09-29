#pragma once

#include <optional>
#include <vector>

#include "res/resource.h"

// Worlds (.wor, tag WOR_, version 3). A level is several worlds loaded together
// (_LA level art, _LD level design, _LGT lighting, _SND sound, _VFX effects, ...).
// Loader: zd_WOR_Load (0x6A35F0). Format notes: docs/formats/world.md.
namespace wor {

// HDR block of the render settings (0x47A920). Only the labelled vectors are named; the
// scalars are kept in file order until their consumers are found.
struct HdrSettings {
    u32 version = 0;
    f32 scalars[16] = {};         // in file order: +0x04 +0x08 +0x0C +0x14 +0x1C +0x24 [+0x18 +0x20 +0x28] +0x2C ...
    f32 blueShiftVector[4] = {};  // t_BlueShiftVector
    f32 luminanceVector[4] = {};  // t_LuminanceVector
    f32 gaussianVector[4] = {};   // t_GaussianVector
    f32 luminanceControl[4] = {}; // t_LuminanceControl: x, y clamp the adapted luminance (ReadExposure)
};

// The post-process object (0x4D4180): colour remap, desaturation, noise, vignette, ...
// Offsets are the object's; only the fields the renderer uses are kept.
struct PostProcessSettings {
    u32 version = 0;
    // +0x2F8: which post effects run. Bit i switches on the effect object in slot i of the post
    // chain (0x4B8170): 0 bloom + lens flares, 1 AA, 2 DOF, 3 refraction, 4 colour remap +
    // desaturation, 5 noise, 6 remanence, 7 box blur, 8 zoom blur, 11 shake, 12 zoom blur
    // extended, 13 TAA, 14 vignette, 15 fullscreen colour, 16 chromatic aberration. An effect
    // also has to pass its own test (0x4B99D0). The loader sets bits 2 and 4 from their switches.
    u32 effects = 0;
    f32 luminanceWeights[4] = {};   // +0x30
    // Bloom (0x4BAC30). The loader forces +0x4 (bloom on) to 1, so every settings block blooms.
    f32 bloomThreshold[4] = {0.75f, 0.75f, 0.75f, 0.65f};  // +0x40: f4_Threshold (rgb, luminance)
    f32 bloomWeight = 1;            // +0x50: blur weight for rgb (and f4_BloomBooster.x)
    f32 bloomAlphaWeight = 1;       // +0x54: blur weight for the luminance in alpha
    f32 bloomAspect = 1;            // +0x58: stretches the blur horizontally (> 1) or vertically
    f32 bloomBoosterA = 0.75f;      // +0x5C
    u32 stars = 0;                  // +0xC: star glare passes (no shipped settings use them)
    u32 bloomFeedback = 0;          // +0x14: brightpass into the previous frame's bloom
    u32 autoLuminance = 0;          // +0x18: threshold follows the adapted luminance (FAKE_HDR_LUM)
    f32 chromaticAberration = 0;    // +0x2F4: green / blue scaled by 1 - 0.01s / 1 - 0.02s about the centre
    bool remapEnabled = false;      // the colour remap switch (effects bit 4)
    u32 remapCurves[4] = {};        // +0x138: .crv for red, green, blue, then a master curve
    f32 saturation = 1;             // +0x124: f4_SaturationParams.a (ENABLE_DESAT)
    f32 noise = 0;                  // +0x174: f4_NoiseParams = (noise / 4, -noise / 8)
    u32 vignetteTexture = 0;        // +0x2CC
    f32 vignetteStrength = 0;       // +0x2D8
    f32 vignetteCenter = 0.5f;      // +0x2DC
    f32 vignetteWidth = 0.5f;       // +0x2E0
};

// Render settings (0x48A200): a world's, after its editor views, or a render-parameter
// volume's (.rdp). Applied to the view by 0x480C60.
struct RenderSettings {
    u32 version = 0;
    // Which parameter groups this block overrides, and how strongly (0x48A200 header and tail).
    // The view keeps, per group, the highest-priority active source (0x6A6940); groups 0x2
    // colours (ambient, light factor, rim...), 0x4 fog, 0x80 bloom, 0x100 DOF, 0x400 colour
    // remap + saturation, 0x800 noise, 0x4000000 vignette, 0x8000000 fullscreen colour,
    // 0x10000000 chromatic aberration (see postprocess.md for the full list).
    u8 priority = 0;              // +1
    u8 viewports = 0xFF;          // +2
    u32 groups = 0x3FFFFFFF;      // +0x10
    f32 fadeIn = 0, fadeOut = 0;  // +8, +0xC: seconds for a group to cross-fade to / away from this block
    u32 color9C = 0;      // +0x9C, handed to 0x476F20 (not identified yet)
    u32 ambient = 0;      // +0xA0 -> ps_GlobalLighting.f4_Ambient (bytes R, G, B)
    u32 colorA4 = 0;      // +0xA4
    f32 lightFactor = 1;  // +0xAC: multiplies lights flagged LightFlags::kScaleByWorldFactor
    f32 envIntensity = 1; // +0xC0: environment light multiplier (f4_ViewBoxCenter.w, 0x4B1490)
    u32 rimColor = 0xFFFFFFFF;  // +0xC4 -> ps_GlobalLighting.f4_rimColor
    HdrSettings hdr;
    PostProcessSettings post;
};

// Render-parameter volume (.rdp, tag RDP): an object component (class 40, loader 0x7ABCA0)
// whose settings replace the world's inside its box. The boxes are in the object's local
// space (the object's transform scales them), inner (full effect) and outer.
struct RenderParams {
    RenderSettings settings;
    f32 boxNear[3] = {};  // po_New->m_boxNear
    f32 boxFar[3] = {};   // po_New->m_boxFar
    bool hasBox = false;
};

RenderParams parseRenderParams(const res::Resource& resource);  // throws core::LoadError

struct World {
    u32 key = 0;
    std::vector<u32> objectKeys;  // references the generic loader resolves (the object list)
    std::vector<res::Ref> refs;   // everything the world references, including its .mdf
    std::optional<RenderSettings> settings;  // missing when the section uses an unsupported layout
};

World parse(u32 key, const res::Resource& resource);  // throws core::LoadError

}  // namespace wor
