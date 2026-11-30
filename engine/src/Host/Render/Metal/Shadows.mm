// Shadows: the spot lights' shadow maps and the sun's cascaded shadow with its screen mask. Metal passes, no class of
// its own (all of it is `Renderer::Impl`).
//   Spot shadow maps: the levels a map is drawn at, the spinning lights' cameras, the casters that each map keeps (the
//     hashes that say a map need not be drawn again) and the pass that draws the maps.
//   The sun: the view's pick of its sun (0x505A40), its four shadow cascades (0x49DA40), their pass into the sun
//     shadow buffer (0x4B3F30) and the pass that makes the screen's shadow mask (0x4AFB60).
// Was: shadows.mm, sun.mm.
// Specified by docs/gameplay/weather.md 6 (the thunder sun); the shaders are lighting/shadowMap.hlsl,
// lighting/deferredLight.hlsl and lighting/shadowFiltering.hlsl.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Render/Metal/Device.h"
#include "Render/Metal/RendererImpl.h"
#include "K3D/SunCascades.h"
#include "K3D/WorldVisuals.h"

namespace Host::Render {

namespace {

// ---- hashing: which casters a map keeps, and what they would draw ----

// FNV-1a over the kept casters' positions (updateShadowCasters)
constexpr u64 kFnvOffsetBasis = 0xCBF29CE484222325ull;
constexpr u64 kFnvPrime = 0x100000001B3ull;

// The mix of hashBytes: a multiply by this odd constant, then h ^= h >> 31
constexpr u64 kHashMixMultiplier = 0xBF58476D1CE4E5B9ull;
constexpr int kHashMixShift = 31;

// [I] The seed of a map's signature (updateShadowRedraws): any constant that is not the FNV basis
constexpr u64 kMapSignatureSeed = 0x6A09E667F3BCC909ull;

// A 64-bit hash of bytes, mixed into `hash`, a word at a time (the tail zero-padded)
u64 hashBytes(u64 hash, const void* data, size_t length) {
    const u8* bytes = static_cast<const u8*>(data);
    auto mix = [&](u64 word) {
        hash = (hash ^ word) * kHashMixMultiplier;
        hash ^= hash >> kHashMixShift;
    };

    for (; length >= 8; bytes += 8, length -= 8) {
        u64 word;
        std::memcpy(&word, bytes, 8);
        mix(word);
    }

    if (length) {
        u64 word = 0;
        std::memcpy(&word, bytes, length);
        mix(word);
    }

    return hash;
}

template <typename T>
u64 hashValue(u64 hash, const T& value) {
    return hashBytes(hash, &value, sizeof(value));
}

// ---- spot shadow maps ----

// The render mask bits of a light (mu32_EditableRenderMask): in the deferred list (0x4000), in the forward list
// (0x8000); the view collects a light that is in one of the two (0x4A93C0 -> 0x505630)
constexpr u32 kRenderMaskLightLists = 0xC000;
constexpr u32 kRenderMaskDeferredList = 0x4000;

// A map's level 0 is 256 texels; each level doubles it (0x49D6C0), up to two levels above (kShadowSize caps it)
constexpr u32 kSpotShadowLevelZeroTexels = 256u;

// [I] The light's push away from itself that is `15 x the bias` (u.light w); the constant is the shadow shader's own
constexpr f32 kSpotShadowLightPushScale = 15.0f;

// A shaft's length is the light's far radius x this, its width the tan of the big alpha x this x the length (0x5063D0)
constexpr f32 kShaftReachScale = 1.05f;

constexpr int kColorChannels = 4;

// ---- the sun ----

// The sun's cascades: pt_Sun holds up to four
constexpr u32 kMaxSunCascades = 4;

// An axis (row) of a placed light's matrix: 0x506E10's +0x20 X, +0x30 Y, +0x40 Z; the matrix holds
// them as its columns (core::Mat4::fromRowAxes)
Gear::Vec3 row(const Gear::Mat4& m, int axis) { return {m.m[axis * 4], m.m[axis * 4 + 1], m.m[axis * 4 + 2]}; }

// DAT_00C6B084: which of the cascades not redrawn every frame takes this frame's turn
constexpr u8 kRotation[16] = {0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0, 4};

// A light's luminance (0x506EB0: luminance x |multiplier| >= 1/255 for the view to collect it)
constexpr f32 kLuminanceRed = 0.299f;
constexpr f32 kLuminanceGreen = 0.587f;
constexpr f32 kLuminanceBlue = 0.114f;
constexpr f32 kMinLightBrightness = 1.0f / 255.0f;

// 0x4B0710: tech_SunStencil marks the pixels facing the light, the light's direction's view-space z below this
// (-sqrt(1/2))
constexpr f32 kSunStencilFacingCosine = -0.70710677f;

// 0x4B4BA0: the mini targets are a quarter of the mask's size, each side rounded up to a multiple of 16; the edge pass's
// pixel shift (VS_SunLR.f4_PixelShift zw) is half a texel
constexpr f32 kSunMiniScale = 0.25f;
constexpr u32 kSunMiniRounding = 15;
constexpr f32 kHalfPixel = 0.5f;

// The caster bias's texel scale: pt bAD (0x4A0330) / 64, squared
constexpr f32 kCasterBiasTexelDivisor = 64.0f;

// The cascade's bias distance factor (+0xDC = f_BiasDist x 0.02)
constexpr f32 kSunBiasDistScale = 0.02f;

// 0x4B3BF0 PS_SunShadowConsts vpValidMad: [I] the multiply-add that tells the shader a tap is inside its viewport
// (x and y scales of the texel size, the constant z, and the far shadow in bytes' units)
constexpr f32 kViewportValidScaleX = -6.6666665f;
constexpr f32 kViewportValidScaleY = -26.666666f;
constexpr f32 kViewportValidConstant = 3.3333333f;
constexpr f32 kByteToUnit = 0.003921569f;  // 1/255

// 0x4B4290's +0x50.. block -> 0x5A8770: c9 = (+0xD4 x 5, 1, 0, +0xDC x 0.2) and a slope-scaled depth bias of
// +0xD8 x 500
constexpr f32 kSunBiasBaseGain = 5.0f;
constexpr f32 kSunBiasDistGain = 0.2f;
constexpr f32 kSunBiasSlopeGain = 500.0f;

}  // namespace

// Spot shadow maps: their levels, the spinning lights' cameras, and the casters' draws.
id<MTLTexture> Renderer::Impl::makeShadowMaps(u32 slices) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor new];
    descriptor.textureType = MTLTextureType2DArray;
    descriptor.pixelFormat = kShadowFormat;
    descriptor.width = kShadowSize;
    descriptor.height = kShadowSize;
    descriptor.arrayLength = std::max(slices, 1u);
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;

    return [device newTextureWithDescriptor:descriptor];
}

// The shadowed spots' levels for this frame (0x49CF40 -> 0x506AC0): with d the camera's
// distance to the light and L its mf_ShadowLodDist, f = (2L - d) / L. At f >= 1 the fade (+0x98)
// is 1 and the level (+0x93) is +0x92; below, the fade is f and the level one lower (unless it's
// 0); below 0 the light has no shadow map (+0x93 = -1) and the fade is 0, which leaves the light
// unshadowed (0x4AFD20) and its shaft black. The map is 256 << level texels (0x49D6C0; twice
// that with view+0x3D0, which only the constructor writes, to 0).
// The spinning lights at this time (0x770770 -> 0x791060): the track runs its OBJ_RotateLocal
// event once per loop, which turns the object's rows about its local X, then Y, then Z axis
// (0x6D7D30, 0x6D7E60, 0x6D7F90). At 60 fps or less each run turns by the full step; above
// that the event runs with the fraction of it the frame covers (DAT_00DAD3BC) and the spin
// slows down, which isn't modelled.
void Renderer::Impl::updateSpinningLights(f32 time) {
    using M3 = std::array<f32, 9>;  // row-major, acting on the rows (X, Y, Z axes)
    auto multiply = [](const M3& a, const M3& b) {
        M3 product{};
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                for (int k = 0; k < 3; k++) {
                    product[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];
                }
            }
        }

        return product;
    };

    for (SpinningLight& spinner : spinningLights) {
        const i64 loops = i64(std::floor(time / spinner.spin.period));
        if (loops == spinner.loops) continue;
        spinner.loops = loops;

        const f32 cosX = std::cos(spinner.spin.step.x);
        const f32 sinX = std::sin(spinner.spin.step.x);
        const f32 cosY = std::cos(spinner.spin.step.y);
        const f32 sinY = std::sin(spinner.spin.step.y);
        const f32 cosZ = std::cos(spinner.spin.step.z);
        const f32 sinZ = std::sin(spinner.spin.step.z);
        const M3 rotateX = {1, 0, 0, 0, cosX, sinX, 0, -sinX, cosX};  // Y' = Y c + Z s, Z' = Z c - Y s
        const M3 rotateY = {cosY, 0, -sinY, 0, 1, 0, sinY, 0, cosY};  // X' = X c - Z s, Z' = Z c + X s
        const M3 rotateZ = {cosZ, sinZ, 0, -sinZ, cosZ, 0, 0, 0, 1};  // X' = X c + Y s, Y' = Y c - X s

        // The turn of the loops so far: one loop's turn (Z after Y after X) raised to the loop count, by squaring
        M3 step = multiply(rotateZ, multiply(rotateY, rotateX));
        M3 total = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        for (i64 remaining = std::max<i64>(loops, 0); remaining; remaining >>= 1, step = multiply(step, step)) {
            if (remaining & 1) total = multiply(step, total);
        }

        Gear::Vec3 axes[3];
        for (int r = 0; r < 3; r++) {
            axes[r] = spinner.axes[0] * total[r * 3] + spinner.axes[1] * total[r * 3 + 1] +
                      spinner.axes[2] * total[r * 3 + 2];
        }

        axes[1] = Gear::normalize(axes[1]);
        axes[2] = Gear::normalize(axes[2]);
        axes[0] = Gear::normalize(axes[0]);

        GpuLight& gpuLight = lights[spinner.light];
        gpuLight.direction[0] = axes[1].x;
        gpuLight.direction[1] = axes[1].y;
        gpuLight.direction[2] = axes[1].z;

        if (spinner.shadow >= 0) {
            ShadowJob& job = shadowJobs[size_t(spinner.shadow)];
            job.viewProj = job.proj * Gear::Mat4::lookAt(job.position, job.position + axes[1], axes[2]);
            copyMatrix(job.viewProj, gpuLight.shadowViewProj);
            if (job.resolution) {
                job.redraw = true;
                shadowsDirty = true;
            }

            if (job.shaft >= 0) {  // 0x5063D0 with the turned axes
                ShaftJob& shaft = shaftJobs[size_t(job.shaft)];
                const f32 length = spinner.farRadius * kShaftReachScale;
                const f32 width = std::tan(spinner.bigAlpha * kShaftReachScale) * length;
                const Gear::Vec3 scaled[3] = {axes[0] * width, axes[1] * length, axes[2] * width};

                for (int r = 0; r < 3; r++) {
                    shaft.world[r * 4] = scaled[r].x;
                    shaft.world[r * 4 + 1] = scaled[r].y;
                    shaft.world[r * 4 + 2] = scaled[r].z;
                }

                copyMatrix(job.viewProj, shaft.lightProj);
            }
        }
    }
}

// Whether the view's lists hold a shadowed spot: a light too dark at load, or hidden by its object, has
// render mask 0 here and draws no map (0x4B3F30 walks the lists), until it is switched on again.
bool Renderer::Impl::shadowLightCollected(const ShadowJob& job) const {
    return job.light >= lightRenderMask.size() || (lightRenderMask[job.light] & kRenderMaskLightLists) != 0;
}

void Renderer::Impl::lightSwitchedOn(size_t index) {
    for (ShadowJob& job : shadowJobs) {
        if (job.light != index || !job.resolution) continue;
        job.redraw = true;
        shadowsDirty = true;
    }
}

// Every frame from the camera position (0x506AC0, lighting.md Spot shadow maps): with d the camera's distance to the
// light and L its +0xC4, f = (2L - d) / L gives the level (+0x93: the light's own at f >= 1, one lower below, none
// below 0), the fade (+0x98) and the resolution the map would be drawn at. Whether the light gets a map is the pool's
// answer (assignShadowMaps, ShadowPool.mm), which needs this frame's sectors.
void Renderer::Impl::updateShadowLevels(Gear::Vec3 camera) {
    for (ShadowJob& job : shadowJobs) {
        const f32 distance = Gear::length(camera - job.position);
        const f32 fadeFraction = job.lodDist > 0 ? (2.0f * job.lodDist - distance) / job.lodDist : -1.0f;
        f32 fade = 1;
        int level = job.maxLevel;

        if (!(fadeFraction >= 0)) {
            fade = 0;
            level = -1;
        } else if (fadeFraction < 1) {
            fade = fadeFraction;
            if (level > 0) level--;
        }

        // 256 << level texels, the level capped at 2 and the size at the map's
        job.level = level;
        job.wantedResolution = level < 0 ? 0 : std::min(kSpotShadowLevelZeroTexels << std::min(level, 2), kShadowSize);
        job.fade = fade;
    }
}

// What a map's resolution means to the rest of the frame: the lighting (the light's resolution and fade), the shaft's
// constants, and the redraw when it changed
void Renderer::Impl::applyShadowResolutions() {
    for (ShadowJob& job : shadowJobs) {
        const u32 resolution = job.lost ? 0 : job.wantedResolution;
        if (resolution != job.resolution) {
            job.resolution = resolution;
            job.redraw = resolution != 0;
            shadowsDirty |= job.redraw;
        }

        GpuLight& gpuLight = lights[job.light];
        gpuLight.color[3] = job.fade;
        gpuLight.normalAtt[1] = f32(resolution);
        if (job.shaft >= 0) {
            ShaftJob& shaft = shaftJobs[size_t(job.shaft)];
            for (int channel = 0; channel < kColorChannels; channel++) {
                shaft.color[channel] = job.shaftColor[channel] * job.fade;
            }

            shaft.lightPos[3] = f32(resolution);
        }
    }
}

// The casters are collected like a view's items, with the shadow camera as the view (0x4B3A90 ->
// 0x4B4150 -> 0x47DDD0, the visibility flags pushed to 0x11, sectors on): through portals and
// visible lists within the map's frustum, a caster only when one of its sectors is reached with
// its sphere inside that volume (0x47D820). The traversal starts at the light: 0x47D990 (flag 2
// clear) takes DAT_00D93CB0 + 0x150, the translation of the device's inverse view (+0x120,
// written by 0x482F90 with the view at +0xE0; DAT_00D93CB0 and DAT_00D93CA0 are the same object,
// 0x477BA0). 0x4B3A90 pushes the face's view (0x47B900) and applies it (0x47B460), and 0x47DDD0
// applies it again before 0x47D990; the face's view inverts the light's rows and position
// (0x49D6C0: 0x506E10, 0x478360), so the start is the light's position. With the light in no
// sector, 0x47E0A0 hands every sector the map's frustum. The game redraws every map every frame;
// the engine redraws a map when the set of casters it keeps changes.
void Renderer::Impl::updateShadowCasters() {
    const bool sectors = sectorSystem && debug.sectors && !sectorSystem->empty();
    for (ShadowJob& job : shadowJobs) {
        if (!job.resolution || !shadowLightCollected(job)) continue;

        LyN::K3D::SectorView view;
        if (sectors) {
            sectorSystem->traverse(
                LyN::K3D::SectorCamera::fromViewProj(job.viewProj, job.position, job.zNear, job.zFar), view);
        }

        // FNV-1a over the kept casters' positions in their lists, and their LOD levels shown
        u64 hash = kFnvOffsetBasis;
        auto mixIn = [&](u64 value) { hash = (hash ^ value) * kFnvPrime; };

        // A kept caster that a level object's placement moved since this map last looked (a door, an animated
        // prop) is drawn somewhere else: the map redraws; one that is not kept changes nothing in it
        bool moved = false;
        auto keep = [&](const DrawItem& item, size_t index) {
            if (!casterKept(item, view)) return;
            mixIn(index * 2 + (lodShown(item) ? 1 : 0));
            moved |= item.placedAt > job.placementSeen;
        };

        for (size_t i = 0; i < shadowSolid.size(); i++) keep(shadowSolid[i], i);
        mixIn(~0ull);
        for (size_t i = 0; i < shadowMasked.size(); i++) keep(shadowMasked[i], i);
        mixIn(~0ull);
        for (size_t i = 0; i < shadowSfx.size(); i++) keep(shadowSfx[i].item, i);

        job.placementSeen = placementSeq;
        if (hash != job.casterSignature || moved) {
            job.casterSignature = hash;
            if (job.resolution) {
                job.redraw = true;
                shadowsDirty = true;
            }
        }

        job.sectors = std::move(view);
    }
}

// Everything a run-time caster's draw into a spot shadow map reads (renderShadowMaps; the shaders
// lighting/shadowMap.hlsl): the draw's mesh, part and material (the mask's texture and threshold), its constants
// (the whole block: the model matrix the vertices take, the rest conservatively), its cull mode and depth range, and
// the bone palette's bytes. A caster whose hash is the one it had when a map was drawn draws the same thing again.
u64 Renderer::Impl::shadowItemHash(const DrawItem& item) const {
    u64 hash = kFnvOffsetBasis;
    hash = hashValue(hash, item.mesh);
    hash = hashValue(hash, item.part);
    hash = hashValue(hash, item.material);
    hash = hashValue(hash, item.material ? (__bridge const void*)item.material->diffuse : nullptr);
    hash = hashValue(hash, item.cull);
    hash = hashValue(hash, item.spotShadow);
    hash = hashValue(hash, item.maxZ);
    hash = hashValue(hash, item.paletteBytes);
    hash = hashBytes(hash, &item.uniforms, sizeof(item.uniforms));
    if (item.palette) {
        hash = hashBytes(hash, item.palette.contents, std::min<size_t>(item.paletteBytes, item.palette.length));
    }

    return hash;
}

// A SplashRabbids caster's draw (renderShadowMaps): its mesh, its constants (the block ZOnly_vs_Main reads: every
// field but the ones of the camera's view, the lighting's precomputed light and the lightmap's scale, which no
// caster shader reads), which of the shaders and whether the mask's, its texture, and the global clock when its
// noise moves the vertices with it (ZOnly_vs_Main's own shader only).
u64 Renderer::Impl::shadowSfxHash(const SfxCaster& caster) const {
    const DrawItem& item = caster.item;
    const SfxMaterial& material = *item.material->sfx;
    SfxUniforms uniforms = sfxUniforms(material, item.uniforms, ForwardLights{}, false);

    std::fill(std::begin(uniforms.modelViewProj), std::end(uniforms.modelViewProj), 0.0f);
    std::fill(std::begin(uniforms.sh), std::end(uniforms.sh), 0.0f);
    std::fill(std::begin(uniforms.lmScale), std::end(uniforms.lmScale), 0.0f);
    std::fill(std::begin(uniforms.lmOffset), std::end(uniforms.lmOffset), 0.0f);

    u64 hash = kFnvOffsetBasis;
    hash = hashValue(hash, item.mesh);
    hash = hashValue(hash, item.part);
    hash = hashValue(hash, item.cull);
    hash = hashValue(hash, caster.mode);
    hash = hashValue(hash, item.material->shadowMask);
    hash = hashValue(hash, (__bridge const void*)material.diffuse);
    hash = hashBytes(hash, &uniforms, sizeof(uniforms));
    if (caster.mode == 0 && (uniforms.features[0] & (Sfx::kNoiseX | Sfx::kNoiseY | Sfx::kNoiseZ))) {
        hash = hashValue(hash, globalTime);
    }

    return hash;
}

// The run-time casters (the items' visuals: the survivor's body, the zombies; the SplashRabbids casters with their
// clocks) redrew every map every frame, "as the original always does". A map is a function of its camera and of the
// draws its kept casters make (renderShadowMaps), so a map whose camera and kept run-time casters' draws are what
// they were when it was drawn comes out as it is: it is left. Everything else that redraws a map (a level
// change, a light turning, a LOD level, a moved level object, a change in which scene casters it keeps) still does,
// and a map that was never drawn and every map of a frame without run-time casters (nothing redraws it then, as
// before) are as they were. (The exe redraws them all every frame; the maps' bytes are the same, which
// ZD_SHADOW_HASH compares.)
// ZD_SHADOW_REDRAW_ALL=1 turns the rule off (every map redraws while a run-time caster exists, the old rule).
void Renderer::Impl::updateShadowRedraws() {
    static const bool redrawAll = Gear::switchGet("ZD_SHADOW_REDRAW_ALL") != nullptr;
    itemShadowSolidHash.resize(itemShadowSolid.size());
    itemShadowMaskedHash.resize(itemShadowMasked.size());

    for (size_t i = 0; i < itemShadowSolid.size(); i++) {
        itemShadowSolidHash[i] = shadowItemHash(itemShadowSolid[i]);
    }

    for (size_t i = 0; i < itemShadowMasked.size(); i++) {
        itemShadowMaskedHash[i] = shadowItemHash(itemShadowMasked[i]);
    }

    shadowSfxHashes.assign(shadowSfx.size(), 0);
    for (size_t i = 0; i < shadowSfx.size(); i++) {
        if (lodShown(shadowSfx[i].item)) shadowSfxHashes[i] = shadowSfxHash(shadowSfx[i]);
    }

    const bool casters = !shadowSfx.empty() || !itemShadowSolid.empty() || !itemShadowMasked.empty();
    for (size_t slice = 0; slice < shadowJobs.size(); slice++) {
        ShadowJob& job = shadowJobs[slice];
        if (!job.resolution || !shadowLightCollected(job)) continue;  // (drawn by renderShadowMaps only when it is)

        // Its camera and bias, the texture it is drawn into, and which run-time casters it keeps (the draw's own
        // test, sectorVisible against the map's sectors) with theirs
        u64 hash = kMapSignatureSeed;
        hash = hashValue(hash, slice);
        hash = hashValue(hash, (__bridge const void*)shadowMaps);
        hash = hashBytes(hash, job.viewProj.m, sizeof(job.viewProj.m));
        hash = hashValue(hash, job.position);
        hash = hashValue(hash, job.resolution);
        hash = hashValue(hash, job.biasTexels);

        for (size_t i = 0; i < itemShadowSolid.size(); i++) {
            if (sectorVisible(itemShadowSolid[i], job.sectors)) {
                hash = hashValue(hashValue(hash, i), itemShadowSolidHash[i]);
            }
        }

        hash = hashValue(hash, ~0ull);
        for (size_t i = 0; i < itemShadowMasked.size(); i++) {
            if (sectorVisible(itemShadowMasked[i], job.sectors)) {
                hash = hashValue(hashValue(hash, i), itemShadowMaskedHash[i]);
            }
        }

        hash = hashValue(hash, ~1ull);
        for (size_t i = 0; i < shadowSfx.size(); i++) {
            if (lodShown(shadowSfx[i].item) && casterKept(shadowSfx[i].item, job.sectors)) {
                hash = hashValue(hashValue(hash, i), shadowSfxHashes[i]);
            }
        }

        job.signature = hash;
        if (casters && (redrawAll || !job.drawn || hash != job.drawnSignature)) {
            job.redraw = true;
            shadowsDirty = true;
        }
    }
}

void Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer> commandBuffer, FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, commandBuffer);  // the palettes this frame made are free again once it completes
    for (size_t slice = 0; slice < shadowJobs.size(); slice++) {
        ShadowJob& job = shadowJobs[slice];
        if (!job.redraw || !shadowLightCollected(job)) continue;  // (a light the lists leave out keeps its redraw)
        job.redraw = false;
        job.drawnSignature = job.signature;
        job.drawn = true;

        // The casters: the items whose sectors this map's traversal reached (updateShadowCasters)
        const LyN::K3D::SectorView& reachedSectors = job.sectors;
        if (debug.logSectors && sectorSystem && !sectorSystem->empty() && library) {  // ZD_LOG_SECTORS
            size_t keptCount = 0;
            size_t totalCount = 0;
            auto count = [&](const DrawItem& item) {
                if (!lodShown(item)) return;
                totalCount++;
                keptCount += casterKept(item, reachedSectors);
            };

            for (const DrawItem& item : shadowSolid) count(item);
            for (const DrawItem& item : shadowMasked) count(item);
            for (const SfxCaster& caster : shadowSfx) count(caster.item);
            Gear::traceWrite(Gear::Channel::Sectors, "shadow map of %s: %s; %zu of %zu casters\n",
                             job.light < lightObjects.size() ? library->nameOf(lightObjects[job.light]).c_str() : "?",
                             sectorSystem->describe(job.sectors).c_str(), keptCount, totalCount);
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = shadowMaps;
        pass.depthAttachment.slice = slice;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "shadow map");
        [encoder setViewport:(MTLViewport){0, 0, double(job.resolution), double(job.resolution), 0, 1}];
        EncoderState& state = EncoderState::of(encoder);  // (this pass's: every set on it goes through the cache)
        state.pipeline(shadow);
        state.depthStencil(depthWrite);
        state.cullMode(MTLCullModeNone);
        const f32 bias = job.biasTexels / f32(job.resolution);  // +0xD4 = +0xD8
        [encoder setDepthBias:0.0f slopeScale:bias clamp:0.0f];

        ShadowUniforms uniforms{};
        copyMatrix(job.viewProj, uniforms.viewProj);
        uniforms.light[0] = job.position.x;
        uniforms.light[1] = job.position.y;
        uniforms.light[2] = job.position.z;
        uniforms.light[3] = kSpotShadowLightPushScale * bias;
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];

        // A caster's render instance scales the push and the slope bias by its own factor (0x5A6580 -> 0x5A8770: the
        // .vii's +0xA4, 1 for nearly every instance): the state is set again only when the factor changes
        f32 appliedFactor = 1.0f;
        auto biasFactorApply = [&](f32 factor) {
            if (factor == appliedFactor) return;
            appliedFactor = factor;
            uniforms.light[3] = kSpotShadowLightPushScale * bias * factor;
            [encoder setDepthBias:0.0f slopeScale:bias * factor clamp:0.0f];
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
        };

        // The casters (see the draw list build): depth batches and the flagged materials'
        // solid layers, then the alpha-tested ones, then the SplashRabbids ones with their own
        // shader or a mask
        for (const DrawItem& item : shadowSolid) {
            if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
            biasFactorApply(item.spotShadowBiasFactor);
            drawItem(encoder, item, stats, false);
        }

        state.pipeline(shadowMask);
        state.fragmentSampler(sampler, 0);
        for (const DrawItem& item : shadowMasked) {
            if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
            biasFactorApply(item.spotShadowBiasFactor);
            drawItem(encoder, item, stats, true);
        }

        // The run-time objects' visuals that cast (visual_items.mm; the first-person body's lower
        // body while it shows), skinned with this frame's palettes
        // (ZD_LOG_ITEMS: whether this map keeps each of them: one of their sectors reached from
        // the camera with their sphere inside the volume it's seen through, the map's frustum)
        auto logCaster = [&](const DrawItem& item, bool kept, const char* how) {
            if (debug.logItems.empty() || !logItem(item.objectKey)) return;
            Gear::traceWrite(
                Gear::Channel::Items, "shadow map of %s (%u texels): item %s part %td (%s) %s\n",
                library && job.light < lightObjects.size() ? library->nameOf(lightObjects[job.light]).c_str() : "?",
                job.resolution, library ? library->nameOf(item.objectKey).c_str() : "?",
                item.part - item.mesh->parts.data(), how, kept ? "drawn" : "culled");
        };

        for (const DrawItem& item : itemShadowSolid) {
            const bool kept = sectorVisible(item, reachedSectors);
            logCaster(item, kept, item.spotShadow == 1 ? "depth batch" : "solid");
            if (!kept) continue;
            state.pipeline(item.palette ? shadowSkinned : shadow);
            biasFactorApply(item.spotShadowBiasFactor);
            drawVisualItem(encoder, item, stats, false, job.resolution, job.resolution);
        }

        for (const DrawItem& item : itemShadowMasked) {
            const bool kept = sectorVisible(item, reachedSectors);
            logCaster(item, kept, "masked");
            if (!kept) continue;
            state.pipeline(item.palette ? shadowMaskSkinned : shadowMask);
            biasFactorApply(item.spotShadowBiasFactor);
            drawVisualItem(encoder, item, stats, true, job.resolution, job.resolution);
        }

        if (!shadowSfx.empty()) {
            state.pipeline(shadowSfxPass);
            SfxShadowUniforms sfxShadowUniforms{};
            std::copy(uniforms.viewProj, uniforms.viewProj + 16, sfxShadowUniforms.viewProj);
            sfxShadowUniforms.time[0] = globalTime;
            for (const SfxCaster& caster : shadowSfx) {
                const DrawItem& item = caster.item;
                if (!lodShown(item) || !casterKept(item, reachedSectors)) continue;
                biasFactorApply(item.spotShadowBiasFactor);
                std::copy(uniforms.light, uniforms.light + 4, sfxShadowUniforms.light);
                const SfxMaterial& material = *item.material->sfx;
                sfxShadowUniforms.mode[0] = caster.mode;
                sfxShadowUniforms.mode[1] =
                    item.material->shadowMask ? 1 : 0;  // 0x5A7E40 with a mask: its pixel shader too
                const SfxUniforms casterUniforms = sfxUniforms(material, item.uniforms, ForwardLights{}, false);
                [encoder setVertexBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setFragmentBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setVertexBytes:&casterUniforms length:sizeof(casterUniforms) atIndex:2];
                state.fragmentTexture(material.diffuse ? material.diffuse : white, 0);
                drawIndexedCached(encoder, item, stats);
            }
        }

        [encoder endEncoding];
    }

    shadowsDirty = false;
}

// The view's sun: the type-9 light (pt_Sun) 0x4AEF60 draws when it's the one the view took as it
// collected its lights (0x505A40), its shadow cascades (0x49DA40) drawn into the sun shadow buffer
// (0x4B3F30 -> 0x4B3A90 -> 0x4B4570), and its screen shadow mask (0x4B0330 -> 0x4AFB60 -> 0x4B5550).
// The lighting adds it per pixel (lighting/deferredLight.hlsl sunLight). The one shipped sun that
// renders is Front Gates' SUN_Thunder, which the thunder script shows and drives through a strike
// (docs/gameplay/weather.md 6).

// The view's sun this frame. The view collects a light (0x4A93C0 -> 0x505630) when it's in one of
// its lists (render mask 0x4000 or 0x8000), bright enough (0x506EB0: luminance x |multiplier| >=
// 1/255) and in a sector it reaches; as each is added, 0x505A40 makes a sun the view's when the view
// has none yet or the one it has lacks flag 2. 0x4AEF60 draws it (case 9) from the deferred list.
// [I] The candidates are taken in the scene's order then the items', where the view collects
// sector by sector (0x4A2230); only SUN_Thunder renders in the shipped data.
void Renderer::Impl::pickSun(const Camera& camera) {
    sun.drawn = false;
    sun.shadowed = false;
    sun.consts = {};

    std::vector<SunCandidate> itemSuns;
    for (const LyN::K3D::LightItem& item : lightItems) {
        if (item.placed.light && item.placed.light->type == LyN::K3D::LightType::Sun) {
            itemSuns.push_back({item.placed, item.multiplier, item.flags, true});
        }
    }

    const SunCandidate* chosen = nullptr;
    auto consider = [&](const SunCandidate& candidate) {
        const LyN::K3D::Light& light = *candidate.placed.light;
        if (!candidate.visible || !(light.editableRenderMask & kRenderMaskLightLists)) return;
        if (!viewSees(light.viewportVisibility)) return;  // the view's masks (0x47D820, its +0x1C from 0x505910)
        const Gear::Vec3 rgb = light.rgb();
        const f32 luminance = kLuminanceRed * rgb.x + kLuminanceGreen * rgb.y + kLuminanceBlue * rgb.z;
        if (luminance * std::fabs(candidate.multiplier) < kMinLightBrightness) return;
        if (!sectorView.sees(candidate.placed.sectors)) return;  // a sun's volume is infinite: sector 0
        if (!chosen || !(chosen->flags & 2)) chosen = &candidate;
    };

    // 0x505A40 runs for each sun the view's collection reaches, in the order it collects them: each takes the view's
    // sun unless the one held has flag 2, so the last collected one wins. The collection's order is the traversal's
    // pairs, then the sector's array (K3D/SectorItems.h); a sun the arrays don't hold (or a view that sees every
    // sector) keeps the scene's suns first, then the registered items'.
    std::vector<const SunCandidate*> order;
    for (const SunCandidate& candidate : sceneSuns) order.push_back(&candidate);
    for (const SunCandidate& candidate : itemSuns) order.push_back(&candidate);

    if (sectorSystem && !sectorView.everything) {
        auto rank = [&](const SunCandidate& candidate) {
            const i32 pair = sectorView.firstPairAny(candidate.placed.sectors);
            if (pair < 0) return LyN::K3D::kNoCollectionRank;

            const u16 sector = sectorView.pairs[size_t(pair)].sector;
            const i32 index = sectorSystem->items().indexOf(
                sector, LyN::K3D::sectorItemKey(candidate.placed.objectKey, candidate.placed.ligKey));
            return index < 0 ? LyN::K3D::kNoCollectionRank : LyN::K3D::collectionRank(u32(pair), u32(index));
        };

        std::stable_sort(order.begin(), order.end(),
                         [&](const SunCandidate* a, const SunCandidate* b) { return rank(*a) < rank(*b); });
    }

    for (const SunCandidate* candidate : order) consider(*candidate);
    if (!chosen || !(chosen->placed.light->editableRenderMask & kRenderMaskDeferredList)) return;

    sun.light = *chosen;
    sun.drawn = true;
    const LyN::K3D::Light& light = *sun.light.placed.light;

    // 0x4B0330: c0 the light's +0x30 (its Y axis, unnormalised) in view space, c1 the colour
    // (0xB60270, bytes / 255; 0x5B0720 leaves it, device flag 0x80 being off on PC) x |multiplier|,
    // blend 6 (subtractive) for a negative one
    const Gear::Vec3 direction = row(sun.light.placed.transform, 1);
    const Gear::Vec3 rgb = light.rgb();
    const f32 intensity = std::fabs(sun.light.multiplier);

    sun.consts.dir[0] = direction.x;
    sun.consts.dir[1] = direction.y;
    sun.consts.dir[2] = direction.z;
    sun.consts.dir[3] = 1.0f;
    sun.consts.color[0] = rgb.x * intensity;
    sun.consts.color[1] = rgb.y * intensity;
    sun.consts.color[2] = rgb.z * intensity;
    sun.consts.color[3] = 1.0f;
    sun.consts.flags[0] = sun.light.flags;

    // 0x4B0710: with no +0x3E0 (only constructors write it, to 0) and the view-space z below
    // -0.70710677, tech_SunStencil marks the pixels facing the light and only they are lit
    sun.consts.flags[1] = Gear::dot(direction, camera.forward()) < kSunStencilFacingCosine ? 1u : 0u;
    sun.consts.flags[3] = sun.light.multiplier < 0.0f ? 1u : 0u;

    // 0x4B0330: shadowed when flag 0x40 is set (the view's sun is this one); 0x4B3F30 draws the
    // buffer only for a sun with cascades (pt_Sun +0). [I] pt_Sun +3 = 1 (a sun without cascades,
    // 0x4B3BF0's zeroed constants and 0x4B5230's other define) isn't mirrored: no shipped sun has it.
    sun.shadowed = (sun.light.flags & LyN::K3D::LightFlags::kCastShadows) && light.sunCascades != 0 &&
                   light.sunMode != 1 && !Gear::switchGet("ZD_NO_SHADOWS");
    sun.consts.flags[2] = sun.shadowed ? 1u : 0u;
}

// 0x49DA40 (from 0x49D670 for a sun's buffer, before its casters are collected), then the mask's
// constants (0x4B3BF0). The camera is the view's (DAT_00D93F54 +0x40: X right, -Z, Y forward rows;
// camera +0x84 the vertical field of view, +0x118 the near plane). Each cascade covers a slice of
// the view frustum between pt_Sun +4 (f_MaxShadowDist) x its splits, seen down the light's Y axis
// in an orthographic box: square, 1.1 x the slice's longer diagonal, its centre snapped to texels,
// its depth range the light volume's half-diagonal around its centre's z. The geometry (the light's view, the slice
// corners, the splits, each cascade's box and the hull volume it collects with) is `K3D/SunCascades.h`, in the exe's
// order of operations; what is here is the redraw rotation, the atlas's constants and the mask's.
//
// About 100 lines, kept whole: its steps share locals, and a file-local step function cannot name `Renderer::Impl`'s
// private types (`SunState`, `SunCascade`) without a header change.
void Renderer::Impl::setupSunShadow(const Camera& camera, f32 aspect) {
    const LyN::K3D::Light& light = *sun.light.placed.light;
    const Gear::Mat4& lightMatrix = sun.light.placed.transform;
    const Gear::Vec3 lightX = row(lightMatrix, 0);
    const Gear::Vec3 lightY = row(lightMatrix, 1);
    const Gear::Vec3 lightZ = row(lightMatrix, 2);
    const Gear::Vec3 lightPosition{lightMatrix.m[12], lightMatrix.m[13], lightMatrix.m[14]};

    // The light's view and depth range (0x506E10's rows X, Z, Y and the position, inverted): x along X, y along Z,
    // depth along Y, over the light volume's half-diagonal around its centre's z
    const LyN::K3D::SunLightSpace lightSpace =
        LyN::K3D::SunLightSpace::make(lightX, lightZ, lightY, lightPosition, light.sunVolumeMin, light.sunVolumeMax);
    const Gear::Mat4& view = lightSpace.view;

    const u32 cascadeCount = std::min<u32>(light.sunCascades, kMaxSunCascades);
    sun.cascadeCount = cascadeCount;
    const f32 atlasWidth = f32(kSunShadowWidth);
    const f32 atlasHeight = f32(kSunShadowHeight);
    const f32 inverseWidth = 1.0f / atlasWidth;
    const f32 inverseHeight = 1.0f / atlasHeight;
    const f32 maxDistance = light.sunMaxShadowDist;

    // The slices' corners: the frustum at f_MaxShadowDist, and at the near plane by the fraction (K3D/SunCascades.h)
    LyN::K3D::SunView sunView;
    sunView.right = camera.right();
    sunView.forward = camera.forward();
    sunView.second = Gear::cross(sunView.right, sunView.forward) * -1.0f;  // the camera matrix's second row, -Z
    sunView.position = camera.position;
    sunView.fieldOfView = camera.fovY;
    sunView.nearPlane = clipNear;
    sunView.aspect = aspect;
    const LyN::K3D::SunSlices slices(sunView, maxDistance);

    // The splits: 1 at the far end, each earlier one f_CascadeFactor x f_CascadeVP x the next, 0 at the near plane
    f32 splits[kMaxSunCascades + 1] = {};
    LyN::K3D::sunCascadeSplits(cascadeCount, light.sunCascadeFactor, light.sunCascadeSplit, splits);

    // Which cascades are redrawn (+0x6C): the first min(+1, n) - 1 every frame, then one of the
    // others in turn (DAT_00C6B084), while the device's +0x1300 is below 2 and the buffer's flag
    // 0x80000 is clear; the first frame of the buffer (0x49C700 sets 0x80000) redraws them all.
    const bool fresh = !sun.map;
    if (fresh) {
        for (u32 i = 0; i < kMaxSunCascades; i++) sun.update[i] = true;
    } else {
        u32 everyFrame = std::min<u32>(cascadeCount, light.sunEveryFrame);
        if (everyFrame == 0) everyFrame = 1;
        const u32 fixed = everyFrame - 1;
        const u32 rest = cascadeCount - fixed;
        for (u32 i = 0; i < kMaxSunCascades; i++) sun.update[i] = i < fixed;
        if (rest) {
            const u32 period = 1u << (rest - 1);
            sun.update[fixed + kRotation[sun.rotation % period]] = true;
            sun.rotation = (sun.rotation + 1) % period;
        }
    }

    const f32 zNear = lightSpace.zNear;
    const f32 zFar = lightSpace.zFar;

    // The caster bias's texel scale: pt bAD (0x4A0330) / 64, squared
    const f32 biasScale = (f32(light.bAD) / kCasterBiasTexelDivisor) * (f32(light.bAD) / kCasterBiasTexelDivisor);
    for (u32 i = 0; i < cascadeCount; i++) {
        SunCascade& cascade = sun.cascades[i];
        cascade.viewportY = i * kSunShadowWidth;  // +0xC4: the viewports stacked down the atlas
        if (!sun.update[i]) continue;

        // ortho NDC -> atlas (+0x80, +0x94, +0xB0, +0xB4)
        cascade.texScale[0] = atlasWidth * 0.5f * inverseWidth;
        cascade.texScale[1] = atlasWidth * -0.5f * inverseHeight;
        cascade.texOffset[0] = (atlasWidth * 0.5f + 0.0f) * inverseWidth;
        cascade.texOffset[1] = (atlasWidth * 0.5f + f32(cascade.viewportY)) * inverseHeight;
        cascade.sizeThreshold = (splits[i + 1] - splits[i]) * light.sunThresholdFarCulling * maxDistance;
        if (Gear::traceOn(Gear::Channel::SunCull))
            Gear::traceWrite(Gear::Channel::SunCull,
                             "sun cascade %u: casters under view distance %.2f left out (f_ThresholdFarCulling %.3f)\n",
                             i, cascade.sizeThreshold / objectDistanceScale, light.sunThresholdFarCulling);
        cascade.view = view;

        // The cascade's box and hull (K3D/SunCascades.h; the box's depth range is the light volume's)
        const LyN::K3D::SunCascadePlacement placement =
            LyN::K3D::placeSunCascade(slices, splits, cascadeCount, i, lightSpace, inverseWidth);

        cascade.left = placement.left;
        cascade.right = placement.right;
        cascade.bottom = placement.bottom;
        cascade.top = placement.top;
        cascade.zNear = zNear;
        cascade.zFar = zFar;

        // The bias (+0xD4, +0xD8, +0xDC): cascade 0's texel x the light's bias scale x the
        // cascade's factors (cascade 0's extent for every cascade, as there)
        const SunCascade& firstCascade = sun.cascades[0];
        const f32 firstTexel =
            std::max(firstCascade.right - firstCascade.left, firstCascade.top - firstCascade.bottom) / atlasWidth *
            biasScale;

        cascade.biasBase = light.sunBiasBase[i] * firstTexel;
        cascade.biasSlope = light.sunBiasSlope[i] * firstTexel;
        cascade.biasDist = light.sunBiasDist[i] * kSunBiasDistScale;

        // +0x10C..+0x118: the ortho projection with the atlas scale and offset
        cascade.projScale[0] = 2.0f / (cascade.right - cascade.left) * cascade.texScale[0];
        cascade.projScale[1] = cascade.texScale[1] * (2.0f / (cascade.top - cascade.bottom));
        cascade.projOffset[0] =
            cascade.texScale[0] * ((cascade.right + cascade.left) / (cascade.left - cascade.right)) +
            cascade.texOffset[0];
        cascade.projOffset[1] =
            cascade.texScale[1] * ((cascade.top + cascade.bottom) / (cascade.bottom - cascade.top)) +
            cascade.texOffset[1];

        // The casters' camera (0x4B4290 -> 0xB63A40, D3D's off-centre ortho, depth 0..1)
        Gear::Mat4 projection;
        projection.at(0, 0) = 2.0f / (cascade.right - cascade.left);
        projection.at(0, 3) = (cascade.left + cascade.right) / (cascade.left - cascade.right);
        projection.at(1, 1) = 2.0f / (cascade.top - cascade.bottom);
        projection.at(1, 3) = (cascade.top + cascade.bottom) / (cascade.bottom - cascade.top);
        projection.at(2, 2) = 1.0f / (cascade.zFar - cascade.zNear);
        projection.at(2, 3) = cascade.zNear / (cascade.zNear - cascade.zFar);
        cascade.viewProj = projection * cascade.view;

        // The collection's volume is the cascade's hull (the +0x60 record, 0x4B4150 -> 0x47C670), not the box's frustum;
        // the casters' least view distance (+0x11C) is applied below.
        if (sectorSystem && debug.sectors && !sectorSystem->empty()) {
            LyN::K3D::SectorCamera sectorCamera =
                LyN::K3D::SectorCamera::fromViewProj(cascade.viewProj, lightPosition, cascade.zNear, cascade.zFar);
            sectorCamera.hull = placement.hull;
            sectorSystem->traverse(sectorCamera, cascade.sectors);
        } else {
            cascade.sectors = LyN::K3D::SectorView{};
        }
    }

    // 0x4B3BF0: PS_SunShadowConsts. f44_ToLightSpace is the view inverse x the buffer's matrix,
    // whose depth row 0x49DA40 last scaled to 0..1 over the last cascade's range; here from world
    // space.
    SunShadowConsts& shadowConsts = sun.shadow;
    shadowConsts = {};
    const SunCascade& lastCascade = sun.cascades[cascadeCount ? cascadeCount - 1 : 0];
    const f32 range = lastCascade.zFar - lastCascade.zNear;
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 4; k++) shadowConsts.toLightSpace[r][k] = view.at(r, k);
    }

    for (int k = 0; k < 4; k++) shadowConsts.toLightSpace[2][k] /= range;
    shadowConsts.toLightSpace[2][3] += lastCascade.zNear / (lastCascade.zNear - lastCascade.zFar);

    for (u32 i = 0; i < kMaxSunCascades; i++) {
        const SunCascade& cascade = sun.cascades[i];
        shadowConsts.projScale[i / 2][(i % 2) * 2] = cascade.projScale[0];
        shadowConsts.projScale[i / 2][(i % 2) * 2 + 1] = cascade.projScale[1];
        shadowConsts.vpOffset[i / 2][(i % 2) * 2] = cascade.projOffset[0];
        shadowConsts.vpOffset[i / 2][(i % 2) * 2 + 1] = cascade.projOffset[1];
        f32* centreOffset =
            i < 2 ? shadowConsts.vpOffset12 : shadowConsts.vpOffset34;  // +0x104, +0x108: -(the viewport's centre)
        centreOffset[(i % 2) * 2] = -cascade.texOffset[0];
        centreOffset[(i % 2) * 2 + 1] = -cascade.texOffset[1];
    }

    shadowConsts.vpValidMad[0] = (inverseWidth * 4.0f + 1.0f) * kViewportValidScaleX;
    shadowConsts.vpValidMad[1] = (inverseHeight * 4.0f + 1.0f) * kViewportValidScaleY;
    shadowConsts.vpValidMad[2] = kViewportValidConstant;
    shadowConsts.vpValidMad[3] = f32(light.sunFarShadow) * kByteToUnit;

    // The jitter: the Rabbids project (DAT_00D935F8 = 1, 0x4628E0) zeroes JitteringConst1, so the
    // four taps sit on a fixed grid a texel apart
    shadowConsts.jittering2[2] = inverseWidth * -1.0f;
    shadowConsts.jittering2[3] = inverseHeight * -1.0f;

    // 0x4B5230: SUN_SHADOW_2 / 3_VIEWPORTS by the cascade count, else 4
    shadowConsts.viewports[0] = (cascadeCount == 2 || cascadeCount == 3) ? cascadeCount : 4;
}

// The sun buffer's cascades (0x4B3F30 -> 0x4B3A90 per cascade redrawn, 0x4B4570 -> 0x4B4720): the
// viewport's depth cleared to 1, then the casters the cascade's collection kept, with the ortho
// bias (0x4B4290's +0x50.. block -> 0x5A8770: c9 = (+0xD4 x 5, 1, 0, +0xDC x 0.2) and a slope-scaled
// depth bias of +0xD8 x 500, each x the per-draw factor, taken as 1 as for the spots). The casters
// are the spot maps' lists (renderShadowMaps).
//
// Kept whole: it is one render pass, and every call on its encoder has to keep its place.
void Renderer::Impl::renderSunShadowMap(id<MTLCommandBuffer> commandBuffer, const Camera& camera, FrameStats& stats) {
    const bool fresh = !sun.map;
    if (fresh) {
        MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                              width:kSunShadowWidth
                                                                                             height:kSunShadowHeight
                                                                                          mipmapped:NO];

        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        sun.map = [device newTextureWithDescriptor:descriptor];
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = sun.map;
    pass.depthAttachment.loadAction = fresh ? MTLLoadActionClear : MTLLoadActionLoad;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun shadow map");
    [encoder setCullMode:MTLCullModeNone];
    const Gear::Vec3 cameraForward = camera.forward();
    const Gear::Vec3 lightDirection = row(sun.light.placed.transform, 1);
    for (u32 i = 0; i < sun.cascadeCount; i++) {
        const SunCascade& cascade = sun.cascades[i];
        if (!sun.update[i]) continue;

        // The cascade's viewport: cleared to depth 1 by a full-screen triangle that always writes
        [encoder setViewport:(MTLViewport){0, double(cascade.viewportY), double(kSunShadowWidth),
                                           double(kSunShadowWidth), 0, 1}];
        [encoder setRenderPipelineState:sunClearPass];
        [encoder setDepthStencilState:depthAlwaysWrite];
        [encoder setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

        [encoder setDepthStencilState:depthWrite];
        [encoder setDepthBias:0.0f slopeScale:cascade.biasSlope * kSunBiasSlopeGain clamp:0.0f];
        ShadowUniforms uniforms{};
        copyMatrix(cascade.viewProj, uniforms.viewProj);
        uniforms.ortho[0] = lightDirection.x;
        uniforms.ortho[1] = lightDirection.y;
        uniforms.ortho[2] = lightDirection.z;
        uniforms.ortho[3] = 1.0f;

        // f4_WorldUserView_TransformZ_Pos: the player's camera's view depth
        uniforms.cameraZ[0] = cameraForward.x;
        uniforms.cameraZ[1] = cameraForward.y;
        uniforms.cameraZ[2] = cameraForward.z;
        uniforms.cameraZ[3] = -Gear::dot(cameraForward, camera.position);
        uniforms.bias[0] = cascade.biasBase * kSunBiasBaseGain;
        uniforms.bias[1] = 1.0f;
        uniforms.bias[3] = cascade.biasDist * kSunBiasDistGain;
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];

        const Frustum frustum(cascade.viewProj);
        auto cascadeKeeps = [&](const DrawItem& item) {
            if (!casterKept(item, cascade.sectors)) return false;

            // 0x4A2230 (0x47D820): a sector's items are sorted by view distance and those below the cascade's
            // least (+0x11C, view +0x2D4) / the view's scale (+0x2F0) are left out; the cascade's collection
            // has flag 0x11, so no item's own far distance applies (the view is orthographic: the scale is the
            // settings' +0xE0 / 100)
            if (debug.viewDistances && item.viewDistance < cascade.sizeThreshold / objectDistanceScale) return false;

            return !cascade.sectors.everything || frustum.overlaps(item.center, item.radius);
        };

        [encoder setRenderPipelineState:shadow];
        for (const DrawItem& item : shadowSolid) {
            if (lodShown(item) && cascadeKeeps(item)) drawItem(encoder, item, stats, false);
        }

        [encoder setRenderPipelineState:shadowMask];
        [encoder setFragmentSamplerState:sampler atIndex:0];
        for (const DrawItem& item : shadowMasked) {
            if (lodShown(item) && cascadeKeeps(item)) drawItem(encoder, item, stats, true);
        }

        for (const DrawItem& item : itemShadowSolid) {
            if (!cascadeKeeps(item)) continue;
            [encoder setRenderPipelineState:item.palette ? shadowSkinned : shadow];
            drawVisualItem(encoder, item, stats, false, kSunShadowWidth, kSunShadowWidth, cascade.viewportY);
        }

        for (const DrawItem& item : itemShadowMasked) {
            if (!cascadeKeeps(item)) continue;
            [encoder setRenderPipelineState:item.palette ? shadowMaskSkinned : shadowMask];
            drawVisualItem(encoder, item, stats, true, kSunShadowWidth, kSunShadowWidth, cascade.viewportY);
        }

        if (!shadowSfx.empty()) {
            [encoder setRenderPipelineState:shadowSfxPass];
            SfxShadowUniforms sfxShadowUniforms{};
            std::copy(uniforms.viewProj, uniforms.viewProj + 16, sfxShadowUniforms.viewProj);
            std::copy(uniforms.ortho, uniforms.ortho + 4, sfxShadowUniforms.ortho);
            std::copy(uniforms.cameraZ, uniforms.cameraZ + 4, sfxShadowUniforms.cameraZ);
            std::copy(uniforms.bias, uniforms.bias + 4, sfxShadowUniforms.bias);
            sfxShadowUniforms.time[0] = globalTime;
            for (const SfxCaster& caster : shadowSfx) {
                const DrawItem& item = caster.item;
                if (!lodShown(item) || !cascadeKeeps(item)) continue;
                const SfxMaterial& material = *item.material->sfx;
                sfxShadowUniforms.mode[0] = caster.mode;
                sfxShadowUniforms.mode[1] = item.material->shadowMask ? 1 : 0;
                const SfxUniforms casterUniforms = sfxUniforms(material, item.uniforms, ForwardLights{}, false);
                [encoder setVertexBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setFragmentBytes:&sfxShadowUniforms length:sizeof(sfxShadowUniforms) atIndex:1];
                [encoder setVertexBytes:&casterUniforms length:sizeof(casterUniforms) atIndex:2];
                [encoder setFragmentTexture:material.diffuse ? material.diffuse : white atIndex:0];
                drawIndexed(encoder, item, stats);
            }
        }
    }

    [encoder endEncoding];
}

// The screen's sun shadow mask (0x4AFB60 -> 0x4B5550 -> 0x4B4AC0, tech_SunShadow_FilteringMediumDB)
// into RenderTargetID_DS2LightingShadow (0x4AEF60: the view's size, made while the view has a sun).
// [I] The mask's format is taken as 8 bits (the view's +0xA5B4, whose writer isn't found).
//
// A sun whose flag 0x20000 is clear (every shipped sun) goes through the quarter-size pass of 0x4B4BA0 first:
// the filter at a quarter of the size ("Sun mini shadow"), tech_SunLR_Edge over it ("Sun mini stencil"), the mask
// made of the mini shadow (tech_SunLR_Copy, sampled bilinearly) and the full-size filter drawn again over it where the
// edges are 0.1 or more (tech_SunLR_Stencil's clip, then 0x4B4AC0 under stencil state 0xB). One with the flag takes
// the full-size filter alone, over the whole screen: [I] the original draws that one through the stencil quad's mark
// (0x4B0710), which no shipped sun uses.
void Renderer::Impl::encodeSunShadowMask(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                         u32 width, u32 height) {
    if (!sun.mask || sun.mask.width != width || sun.mask.height != height) {
        sun.mask = makeTarget(MTLPixelFormatR8Unorm, width, height);
    }

    if (sun.light.flags & LyN::K3D::LightFlags::kSunFullSizeMask) {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = sun.mask;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun shadow mask");
        [encoder setRenderPipelineState:sunMaskPass];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
        [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
        [encoder setFragmentTexture:sun.map atIndex:1];
        [encoder setFragmentSamplerState:shadowSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
        return;
    }

    // 0x4B4BA0: each side of the mini targets is a quarter of the mask's (truncated), rounded up to 16, 1 at least
    auto miniSide = [](u32 side) {
        const u32 rounded = (u32(f32(side) * kSunMiniScale) + kSunMiniRounding) & ~kSunMiniRounding;
        return rounded ? rounded : 1u;
    };

    const u32 miniWidth = miniSide(width);
    const u32 miniHeight = miniSide(height);
    if (!sun.miniShadow || sun.miniShadow.width != miniWidth || sun.miniShadow.height != miniHeight) {
        sun.miniShadow = makeTarget(MTLPixelFormatR8Unorm, miniWidth, miniHeight);
        sun.miniEdge = makeTarget(MTLPixelFormatR8Unorm, miniWidth, miniHeight);
    }

    // The filter at the mini pixels
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.miniShadow;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "sun mini shadow");
    [encoder setRenderPipelineState:sunLRShadowPass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
    [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder setFragmentTexture:sun.map atIndex:1];
    [encoder setFragmentSamplerState:shadowSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    // Its edges: VS_SunLR.f4_PixelShift (c150) = (1 / w, 1 / h, 0.5 / w, 0.5 / h) of the mini target
    pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.miniEdge;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    encoder = beginPass(commandBuffer, pass, "sun mini stencil");
    const f32 inverseMiniWidth = 1.0f / f32(miniWidth);
    const f32 inverseMiniHeight = 1.0f / f32(miniHeight);
    const f32 pixelShift[4] = {inverseMiniWidth, inverseMiniHeight, inverseMiniWidth * kHalfPixel,
                               inverseMiniHeight * kHalfPixel};
    [encoder setRenderPipelineState:sunLREdgePass];
    [encoder setFragmentBytes:pixelShift length:sizeof(pixelShift) atIndex:0];
    [encoder setFragmentTexture:sun.miniShadow atIndex:3];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    // The mask: the mini shadow upsampled, then the full-size filter where the edges are
    pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.mask;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    encoder = beginPass(commandBuffer, pass, "sun shadow mask");
    [encoder setRenderPipelineState:sunLRCopyPass];
    [encoder setFragmentTexture:sun.miniShadow atIndex:3];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder setRenderPipelineState:sunLRRefinePass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
    [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder setFragmentTexture:sun.map atIndex:1];
    [encoder setFragmentTexture:sun.miniEdge atIndex:2];
    [encoder setFragmentSamplerState:shadowSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

}  // namespace Host::Render
