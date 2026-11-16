#include "RenderParams/RenderParamsModifier.h"

namespace LyN::RenderParams {

Modifier::Modifier(u32 fileKey, u32 worldKey, u32 headerFlags, const LyN::World::RenderSettings& settings,
                   LyN::K3D::RenderParamsManager* manager)
    : LyN::Objects::Modifier(kType, fileKey, worldKey), headerFlags_(headerFlags), settings_(settings),
      fileSettings_(settings), manager_(manager) {
    block_.key = fileKey;
    block_.settings = &settings_;
    block_.priority = settings.priority;
    block_.viewports = settings.viewports;
    block_.groups = settings.groups;
    block_.fadeIn = fileFadeIn_ = settings.fadeIn;
    block_.fadeOut = fileFadeOut_ = settings.fadeOut;
    appliedSet((headerFlags & 1) != 0);  // 0x63EBC0
}

Modifier::~Modifier() {
    if (manager_) manager_->blockForget(&block_);
}

void Modifier::prepare() {
    // 0x747380: a world's block (flag 0x40) goes in the global list each frame; [I] an object's
    // (the volumes' list +0x4A84, once) isn't made here. 0x6A2270 calls it for the applied ones
    if (manager_ && applied()) manager_->globalAdd(&block_);
}

void Modifier::setf(u64 key, f32 value) {
    // 0x7AA910: param (the key's low 16 bits) 0x67..0x644 with index 0
    if ((key >> 16) != 0) return;
    switch (key & 0xFFFF) {
        case 0x67:
            block_.fadeIn = settings_.fadeIn = value;
            break;     // +8
        case 0x68:
            block_.fadeOut = settings_.fadeOut = value;
            break;   // +0xC
        case 0x6E:
        case 0x6F:
        case 0x70:
        case 0x71:                     // +0xB0..+0xBC
            settings_.precompGroups[(key & 0xFFFF) - 0x6E] = value;
            break;
        case 0x72:
            settings_.envIntensity = value;
            break;               // +0xC0
        case 0x96:
            settings_.border.size = value;
            break;                // +0x74C
        case 0xDC:
            settings_.ao.contrast = value;
            break;                // +0xCC
        case 0x140:
            settings_.camera.far = value;
            break;                // +0xD4
        case 0x147:
            settings_.camera.near = value;
            break;               // +0xD8
        case 0x141:
            settings_.camera.distanceScale = value;
            break;      // +0xE0
        case 0x142:
            settings_.camera.objectDistance = value;
            break;     // +0xE4
        case 0x1A6:
            settings_.fog.density = value;
            break;               // +0x108
        case 0x1A8:
            settings_.fog.maxFog = value;
            break;                // +0x10C

        // Settings +0x220 is the post-process object (0x48A200 -> 0x4D4180).
        // 0x7AA910 writes these fields directly; the view reads the live block each frame.
        case 0x3E9:
            settings_.post.dofBlurSpread = value;
            break;  // +0x328
        case 0x3EA:
            settings_.post.dofBorder = value;
            break;      // +0x32C
        case 0x3EC:
            settings_.post.dofNear[0] = value;
            break;     // +0x314
        case 0x3ED:
            settings_.post.dofNear[1] = value;
            break;     // +0x318
        case 0x3EF:
            settings_.post.dofFar[0] = value;
            break;      // +0x320
        case 0x3F0:
            settings_.post.dofFar[1] = value;

            break;      // +0x324
        case 0x4B1:
            settings_.post.vignetteStrength = value;
            break;  // +0x4F8
        case 0x4B2:
            settings_.post.vignetteCenter = value;
            break;    // +0x4FC
        case 0x4B3:
            settings_.post.vignetteWidth = value;
            break;     // +0x500
        case 0x641:
        case 0x642:
        case 0x643:
        case 0x644:
            settings_.post.zoomBlur[(key & 0xFFFF) - 0x641] = value;
            break;  // +0x3E0..+0x3EC
        case 0x515:
            settings_.post.noise = value;
            break;            // +0x394

        // The post-process object's bloom block (settings +0x220 + its offset)
        case 0x5DD:
            settings_.post.bloomWeight = value;
            break;       // +0x270
        case 0x5DE:
            settings_.post.bloomAlphaWeight = value;
            break;  // +0x274
        case 0x5DF:
            settings_.post.bloomAspect = value;
            break;       // +0x278
        case 0x5E0:
            settings_.post.bloomRadius = value;
            break;       // +0x2B0 (and +0x2B4 := 0, unmodelled)
        case 0x612:
            settings_.post.fogSaturation = value;

            break;     // +0x2E0
        case 0x613:
            settings_.post.fogDepth[0] = value;
            break;       // +0x2EC
        case 0x614:
            settings_.post.fogDepth[1] = value;
            break;       // +0x2F0
        case 0x615:
            settings_.post.fogDensity = value;
            break;        // +0x2E8
        case 0x616:
            settings_.post.bloomMergeScale = value;
            break;   // +0x2E4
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
    if ((key >> 16) != 0) return;
    const u32 v = u32(value);

    switch (key & 0xFFFF) {
        case 1:
            block_.priority = settings_.priority = u8(v);
            break;    // +1
        case 2:
            block_.viewports = settings_.viewports = u8(v);
            break;  // +2
        case 100:
            settings_.color9C = v;
            break;                         // +0x9C
        case 0x65:
            settings_.ambient = v;
            break;                        // +0xA0
        case 0x66:
            settings_.colorA4 = v;
            break;                        // +0xA4
        case 200:
            settings_.ao.enabled = v;
            break;                      // +0xC8
        case 0xC9:
            settings_.ao.reserved = v;
            break;                    // +0xD0
        case 400:
            settings_.fog.flags = v;
            break;                       // +0xFC
        case 0x191:
            settings_.fog.color = v;
            break;                     // +0x100
        case 600:
            settings_.aa.enabled = v != 0;
            break;                 // +0x1DC
        case 0x259:
            settings_.aa.flags = v;
            break;                      // +0x1E0
        case 0x514:
            effectSet(v != 0, 0x20);
            break;
        case 900:
            effectSet(v != 0, 0x1000);
            break;
        case 800:
            effectSet(v != 0, 0x800);
            break;
        case 1000:
            effectSet(v != 0, 0x4);
            break;
        case 0x44C:
            effectSet(v != 0, 0x200);
            break;
        case 0x4B0:
            effectSet(v != 0, 0x4000);
            break;
        case 0x578:
            effectSet(v != 0, 0x40);
            break;
        case 0x5DC:
            effectSet(v != 0, 0x1);
            break;
        case 0x640:
            effectSet(v != 0, 0x100);
            break;
        case 0x60E:  // +0x244 (bloom depth fog), with +0x2F8 (a float, 1.0 / 0, not kept) set to match
            settings_.post.depthFog = v != 0 || (value >> 32) != 0;
            break;
        case 0x60F:
            settings_.post.fogColorLow = v;
            break;              // +0x2D4
        case 0x610:
            settings_.post.fogColorHigh = v;
            break;             // +0x2D8
        case 0x611:
            settings_.post.fogBloomRange = v;
            break;            // +0x2DC
        default:
            break;
    }
}

void Modifier::reinit() {
    // 0x7475B0: 0x7479C0 copies +0x30 over +0x2C when the header has 0x10000; 0x63EBC0
    if (headerFlags_ & 0x10000) {
        block_.fadeIn = fileFadeIn_;
        block_.fadeOut = fileFadeOut_;
        settings_ = fileSettings_;
    }

    appliedSet((headerFlags_ & 1) != 0);
}

}  // namespace LyN::RenderParams
