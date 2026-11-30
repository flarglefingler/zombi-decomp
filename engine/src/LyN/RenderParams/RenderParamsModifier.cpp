#include "RenderParams/RenderParamsModifier.h"

#include "Objects/GameObject.h"
#include "World/Objects.h"

// The RDP modifier (class 0x28): see RenderParamsModifier.h.
//   Modifier::Modifier / ~Modifier   register the block with K3D's render parameters, forget it
//   Modifier::prepare                a world's applied block joins the frame's sources (0x747380)
//   Modifier::setf / seti            MDF_Setf (0x7AA910) and MDF_Seti (0x7AB580): the block's float and integer fields
//   Modifier::effectSet              one post effect on or off (0x7A9650)
//   Modifier::reinit                 the world's reinit restores the file's settings (0x7475B0)
// Was: modifier.h / modifier.cpp of rdp (RenderParams/); the file only keeps its name.
// Specified by docs/formats/postprocess.md (render parameters).
//
// setf and seti are long switches over the parameter keys of the exe's own routines; they stay whole, one case a
// parameter, with the key named after the settings field it writes.

namespace LyN::RenderParams {

namespace {

// The modifier header's flags (0x63EBC0, 0x7479C0)
constexpr u32 kHeaderFlagApplied = 1;                 // bit 0: applied when the level loads
constexpr u32 kHeaderFlagKeepSettingsCopy = 0x10000;  // a copy of the settings is kept, which the reinit restores

// A parameter key (the u64 MDF_Setf / MDF_Seti are given): the parameter in the low 16 bits, the index above (0 only)
constexpr int kKeyIndexShift = 16;
constexpr u64 kKeyParamMask = 0xFFFF;

// The upper 32 bits of the integer value MDF_Seti is given (the depth-fog switch looks at them too)
constexpr int kValueUpperShift = 32;

// The float parameters MDF_Setf takes (0x7AA910: 0x67..0x644 with index 0), by the settings field they write
constexpr u32 kParamFadeIn = 0x67;
constexpr u32 kParamFadeOut = 0x68;
constexpr u32 kParamPrecompGroup0 = 0x6E;  // 0x6E..0x71: the precomputed light's group factors
constexpr u32 kParamPrecompGroup1 = 0x6F;
constexpr u32 kParamPrecompGroup2 = 0x70;
constexpr u32 kParamPrecompGroup3 = 0x71;
constexpr u32 kParamEnvironmentIntensity = 0x72;
constexpr u32 kParamBorderSize = 0x96;
constexpr u32 kParamAoContrast = 0xDC;
constexpr u32 kParamCameraFar = 0x140;
constexpr u32 kParamCameraDistanceScale = 0x141;
constexpr u32 kParamCameraObjectDistance = 0x142;
constexpr u32 kParamCameraNear = 0x147;
constexpr u32 kParamFogDensity = 0x1A6;
constexpr u32 kParamFogMax = 0x1A8;
constexpr u32 kParamDofBlurSpread = 0x3E9;
constexpr u32 kParamDofBorder = 0x3EA;
constexpr u32 kParamDofNear0 = 0x3EC;
constexpr u32 kParamDofNear1 = 0x3ED;
constexpr u32 kParamDofFar0 = 0x3EF;
constexpr u32 kParamDofFar1 = 0x3F0;
constexpr u32 kParamVignetteStrength = 0x4B1;
constexpr u32 kParamVignetteCenter = 0x4B2;
constexpr u32 kParamVignetteWidth = 0x4B3;
constexpr u32 kParamNoise = 0x515;
constexpr u32 kParamBloomWeight = 0x5DD;
constexpr u32 kParamBloomAlphaWeight = 0x5DE;
constexpr u32 kParamBloomAspect = 0x5DF;
constexpr u32 kParamBloomRadius = 0x5E0;
constexpr u32 kParamPostFogSaturation = 0x612;
constexpr u32 kParamPostFogDepth0 = 0x613;
constexpr u32 kParamPostFogDepth1 = 0x614;
constexpr u32 kParamPostFogDensity = 0x615;
constexpr u32 kParamBloomMergeScale = 0x616;
constexpr u32 kParamZoomBlur0 = 0x641;  // 0x641..0x644: the zoom blur's centre, strength and opacity
constexpr u32 kParamZoomBlur1 = 0x642;
constexpr u32 kParamZoomBlur2 = 0x643;
constexpr u32 kParamZoomBlur3 = 0x644;

// The integer parameters MDF_Seti takes (0x7AB580), by the settings field they write or the effect they switch
constexpr u32 kParamPriority = 1;
constexpr u32 kParamViewports = 2;
constexpr u32 kParamColor9C = 100;
constexpr u32 kParamAmbient = 0x65;
constexpr u32 kParamColorA4 = 0x66;
constexpr u32 kParamAoEnabled = 200;
constexpr u32 kParamAoReserved = 0xC9;
constexpr u32 kParamFogFlags = 400;
constexpr u32 kParamFogColor = 0x191;
constexpr u32 kParamAaEnabled = 600;
constexpr u32 kParamAaFlags = 0x259;
constexpr u32 kParamEffectNoise = 0x514;
constexpr u32 kParamEffectZoomBlurExtended = 900;
constexpr u32 kParamEffectShake = 800;
constexpr u32 kParamEffectDepthOfField = 1000;
constexpr u32 kParamEffectBoxBlur = 0x44C;
constexpr u32 kParamEffectVignette = 0x4B0;
constexpr u32 kParamEffectRemanence = 0x578;
constexpr u32 kParamEffectBloom = 0x5DC;
constexpr u32 kParamEffectZoomBlur = 0x640;
constexpr u32 kParamDepthFog = 0x60E;
constexpr u32 kParamFogColorLow = 0x60F;
constexpr u32 kParamFogColorHigh = 0x610;
constexpr u32 kParamFogBloomRange = 0x611;

// The post chain's effect mask, one bit a slot (settings +0x518; docs/formats/postprocess.md, the effect table)
constexpr u32 kEffectBloom = 0x1;                 // bit 0: bloom + lens flares
constexpr u32 kEffectDepthOfField = 0x4;          // bit 2
constexpr u32 kEffectNoise = 0x20;                // bit 5
constexpr u32 kEffectRemanence = 0x40;            // bit 6
constexpr u32 kEffectZoomBlur = 0x100;            // bit 8
constexpr u32 kEffectBoxBlur = 0x200;             // bit 9
constexpr u32 kEffectShake = 0x800;               // bit 11
constexpr u32 kEffectZoomBlurExtended = 0x1000;   // bit 12
constexpr u32 kEffectVignette = 0x4000;           // bit 14

}  // namespace

Modifier::Modifier(u32 fileKey, u32 worldKey, u32 headerFlags, const LyN::World::RenderSettings& settings,
                   LyN::K3D::RenderParamsManager* manager, bool volume)
    : LyN::Objects::Modifier(kType, fileKey, worldKey), headerFlags_(headerFlags), settings_(settings),
      fileSettings_(settings), manager_(manager), volume_(volume) {
    block_.key = fileKey;
    block_.settings = &settings_;
    block_.priority = settings.priority;
    block_.viewports = settings.viewports;
    block_.groups = settings.groups;
    block_.fadeIn = fileFadeIn_ = settings.fadeIn;
    block_.fadeOut = fileFadeOut_ = settings.fadeOut;
    appliedSet((headerFlags & kHeaderFlagApplied) != 0);  // 0x63EBC0
}

Modifier::~Modifier() {
    if (manager_) manager_->blockForget(&block_);
}

void Modifier::prepare() {
    // 0x747380: a world's block (flag 0x40) goes in the global list each frame (0x6A2270 calls it for the applied
    // ones); an object's (flag 0x40 clear) goes in the volumes' list +0x4A84 once, +0x4C set, when the object pass
    // prepares it (0x63D8B0: its object applies and is active, the modifier's flags 0x2002)
    if (!manager_ || !applied()) return;

    if (!volume_) {
        manager_->globalAdd(&block_);
        return;
    }

    // 0x63B9C0 prepares only an object the pass would apply (0x602FE0), which the world's modifiers don't need
    if (registered_ || !owner() || !owner()->world().objectActive(*owner())) return;
    manager_->volumeActiveSet(objectKey(), true);
    registered_ = true;
}

void Modifier::applyChanged(bool applies, bool) {
    // 0x747420: not for a world's block (+0xC & 0x40), and only with the apply off
    if (!manager_ || !volume_ || applies) return;

    manager_->volumeActiveSet(objectKey(), false);
    registered_ = false;
}

void Modifier::setf(u64 key, f32 value) {
    // 0x7AA910: param (the key's low 16 bits) 0x67..0x644 with index 0
    if ((key >> kKeyIndexShift) != 0) return;

    switch (key & kKeyParamMask) {
        case kParamFadeIn:  // +8
            block_.fadeIn = settings_.fadeIn = value;
            break;

        case kParamFadeOut:  // +0xC
            block_.fadeOut = settings_.fadeOut = value;
            break;

        case kParamPrecompGroup0:
        case kParamPrecompGroup1:
        case kParamPrecompGroup2:
        case kParamPrecompGroup3:  // +0xB0..+0xBC
            settings_.precompGroups[(key & kKeyParamMask) - kParamPrecompGroup0] = value;
            break;

        case kParamEnvironmentIntensity:  // +0xC0
            settings_.envIntensity = value;
            break;

        case kParamBorderSize:  // +0x74C
            settings_.border.size = value;
            break;

        case kParamAoContrast:  // +0xCC
            settings_.ao.contrast = value;
            break;

        case kParamCameraFar:  // +0xD4
            settings_.camera.far = value;
            break;

        case kParamCameraNear:  // +0xD8
            settings_.camera.near = value;
            break;

        case kParamCameraDistanceScale:  // +0xE0
            settings_.camera.distanceScale = value;
            break;

        case kParamCameraObjectDistance:  // +0xE4
            settings_.camera.objectDistance = value;
            break;

        case kParamFogDensity:  // +0x108
            settings_.fog.density = value;
            break;

        case kParamFogMax:  // +0x10C
            settings_.fog.maxFog = value;
            break;

        // Settings +0x220 is the post-process object (0x48A200 -> 0x4D4180).
        // 0x7AA910 writes these fields directly; the view reads the live block each frame.
        case kParamDofBlurSpread:  // +0x328
            settings_.post.dofBlurSpread = value;
            break;

        case kParamDofBorder:  // +0x32C
            settings_.post.dofBorder = value;
            break;

        case kParamDofNear0:  // +0x314
            settings_.post.dofNear[0] = value;
            break;

        case kParamDofNear1:  // +0x318
            settings_.post.dofNear[1] = value;
            break;

        case kParamDofFar0:  // +0x320
            settings_.post.dofFar[0] = value;
            break;

        case kParamDofFar1:  // +0x324
            settings_.post.dofFar[1] = value;
            break;

        case kParamVignetteStrength:  // +0x4F8
            settings_.post.vignetteStrength = value;
            break;

        case kParamVignetteCenter:  // +0x4FC
            settings_.post.vignetteCenter = value;
            break;

        case kParamVignetteWidth:  // +0x500
            settings_.post.vignetteWidth = value;
            break;

        case kParamZoomBlur0:
        case kParamZoomBlur1:
        case kParamZoomBlur2:
        case kParamZoomBlur3:  // +0x3E0..+0x3EC
            settings_.post.zoomBlur[(key & kKeyParamMask) - kParamZoomBlur0] = value;
            break;

        case kParamNoise:  // +0x394
            settings_.post.noise = value;
            break;

        // The post-process object's bloom block (settings +0x220 + its offset)
        case kParamBloomWeight:  // +0x270
            settings_.post.bloomWeight = value;
            break;

        case kParamBloomAlphaWeight:  // +0x274
            settings_.post.bloomAlphaWeight = value;
            break;

        case kParamBloomAspect:  // +0x278
            settings_.post.bloomAspect = value;
            break;

        case kParamBloomRadius:  // +0x2B0 (and +0x2B4 := 0, unmodelled)
            settings_.post.bloomRadius = value;
            break;

        case kParamPostFogSaturation:  // +0x2E0
            settings_.post.fogSaturation = value;
            break;

        case kParamPostFogDepth0:  // +0x2EC
            settings_.post.fogDepth[0] = value;
            break;

        case kParamPostFogDepth1:  // +0x2F0
            settings_.post.fogDepth[1] = value;
            break;

        case kParamPostFogDensity:  // +0x2E8
            settings_.post.fogDensity = value;
            break;

        case kParamBloomMergeScale:  // +0x2E4
            settings_.post.bloomMergeScale = value;
            break;

        default:
            break;
    }
}

// 0x7A9650: switches one effect of the block's post-process object on or off (its effect mask,
// settings +0x518); the exe also ORs the effect's parameter group into four words at +0x14..+0x20
// that the engine's settings don't keep.
void Modifier::effectSet(bool on, u32 effectBit) {
    if (on)
        settings_.post.effects |= effectBit;
    else
        settings_.post.effects &= ~effectBit;
}

void Modifier::seti(u64 key, i64 value) {
    // 0x7AB580: the parameter in the key's low 16 bits, the index (0 only) above
    if ((key >> kKeyIndexShift) != 0) return;
    const u32 intValue = u32(value);

    switch (key & kKeyParamMask) {
        case kParamPriority:  // +1
            block_.priority = settings_.priority = u8(intValue);
            break;

        case kParamViewports:  // +2
            block_.viewports = settings_.viewports = u8(intValue);
            break;

        case kParamColor9C:  // +0x9C
            settings_.color9C = intValue;
            break;

        case kParamAmbient:  // +0xA0
            settings_.ambient = intValue;
            break;

        case kParamColorA4:  // +0xA4
            settings_.colorA4 = intValue;
            break;

        case kParamAoEnabled:  // +0xC8
            settings_.ao.enabled = intValue;
            break;

        case kParamAoReserved:  // +0xD0
            settings_.ao.reserved = intValue;
            break;

        case kParamFogFlags:  // +0xFC
            settings_.fog.flags = intValue;
            break;

        case kParamFogColor:  // +0x100
            settings_.fog.color = intValue;
            break;

        case kParamAaEnabled:  // +0x1DC
            settings_.aa.enabled = intValue != 0;
            break;

        case kParamAaFlags:  // +0x1E0
            settings_.aa.flags = intValue;
            break;

        case kParamEffectNoise:
            effectSet(intValue != 0, kEffectNoise);
            break;

        case kParamEffectZoomBlurExtended:
            effectSet(intValue != 0, kEffectZoomBlurExtended);
            break;

        case kParamEffectShake:
            effectSet(intValue != 0, kEffectShake);
            break;

        case kParamEffectDepthOfField:
            effectSet(intValue != 0, kEffectDepthOfField);
            break;

        case kParamEffectBoxBlur:
            effectSet(intValue != 0, kEffectBoxBlur);
            break;

        case kParamEffectVignette:
            effectSet(intValue != 0, kEffectVignette);
            break;

        case kParamEffectRemanence:
            effectSet(intValue != 0, kEffectRemanence);
            break;

        case kParamEffectBloom:
            effectSet(intValue != 0, kEffectBloom);
            break;

        case kParamEffectZoomBlur:
            effectSet(intValue != 0, kEffectZoomBlur);
            break;

        case kParamDepthFog:  // +0x244 (bloom depth fog), with +0x2F8 (a float, 1.0 / 0, not kept) set to match
            settings_.post.depthFog = intValue != 0 || (value >> kValueUpperShift) != 0;
            break;

        case kParamFogColorLow:  // +0x2D4
            settings_.post.fogColorLow = intValue;
            break;

        case kParamFogColorHigh:  // +0x2D8
            settings_.post.fogColorHigh = intValue;
            break;

        case kParamFogBloomRange:  // +0x2DC
            settings_.post.fogBloomRange = intValue;
            break;

        default:
            break;
    }
}

void Modifier::reinit() {
    // 0x7475B0: 0x7479C0 copies +0x30 over +0x2C when the header has 0x10000; 0x63EBC0
    if (headerFlags_ & kHeaderFlagKeepSettingsCopy) {
        block_.fadeIn = fileFadeIn_;
        block_.fadeOut = fileFadeOut_;
        settings_ = fileSettings_;
    }

    appliedSet((headerFlags_ & kHeaderFlagApplied) != 0);
}

}  // namespace LyN::RenderParams
