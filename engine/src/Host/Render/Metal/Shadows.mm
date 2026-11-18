#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include "Render/Metal/RendererImpl.h"
#include "Render/Metal/Device.h"
#include "Gear/Logging/DebugSwitches.h"

// Shadows (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   shadows.mm                         (no class of its own)
//   sun.mm                             (no class of its own)

namespace Host::Render {

// Spot shadow maps: their levels, the spinning lights' cameras, and the casters' draws.
id<MTLTexture> Renderer::Impl::makeShadowMaps(u32 slices) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor new];
    d.textureType = MTLTextureType2DArray;
    d.pixelFormat = kShadowFormat;
    d.width = kShadowSize;
    d.height = kShadowSize;
    d.arrayLength = std::max(slices, 1u);
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;

    return [device newTextureWithDescriptor:d];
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
    auto mul = [](const M3& a, const M3& b) {
        M3 r{};
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                for (int k = 0; k < 3; k++) r[i * 3 + j] += a[i * 3 + k] * b[k * 3 + j];

        return r;
    };

    for (SpinningLight& sp : spinningLights) {
        const i64 loops = i64(std::floor(time / sp.spin.period));
        if (loops == sp.loops) continue;
        sp.loops = loops;
        const f32 cx = std::cos(sp.spin.step.x), sx = std::sin(sp.spin.step.x);
        const f32 cy = std::cos(sp.spin.step.y), sy = std::sin(sp.spin.step.y);
        const f32 cz = std::cos(sp.spin.step.z), sz = std::sin(sp.spin.step.z);
        const M3 rx = {1, 0, 0, 0, cx, sx, 0, -sx, cx};  // Y' = Y c + Z s, Z' = Z c - Y s
        const M3 ry = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};  // X' = X c - Z s, Z' = Z c + X s
        const M3 rz = {cz, sz, 0, -sz, cz, 0, 0, 0, 1};  // X' = X c + Y s, Y' = Y c - X s
        M3 step = mul(rz, mul(ry, rx)), total = {1, 0, 0, 0, 1, 0, 0, 0, 1};

        for (i64 n = std::max<i64>(loops, 0); n; n >>= 1, step = mul(step, step))
            if (n & 1) total = mul(step, total);
        Gear::Vec3 axes[3];
        for (int r = 0; r < 3; r++)
            axes[r] = sp.axes[0] * total[r * 3] + sp.axes[1] * total[r * 3 + 1] + sp.axes[2] * total[r * 3 + 2];
        axes[1] = Gear::normalize(axes[1]);
        axes[2] = Gear::normalize(axes[2]);
        axes[0] = Gear::normalize(axes[0]);
        GpuLight& g = lights[sp.light];
        g.direction[0] = axes[1].x, g.direction[1] = axes[1].y, g.direction[2] = axes[1].z;
        if (sp.shadow >= 0) {
            ShadowJob& job = shadowJobs[size_t(sp.shadow)];
            job.viewProj = job.proj * Gear::Mat4::lookAt(job.position, job.position + axes[1], axes[2]);
            copyMatrix(job.viewProj, g.shadowViewProj);
            if (job.resolution) job.redraw = true, shadowsDirty = true;
            if (job.shaft >= 0) {  // 0x5063D0 with the turned axes
                ShaftJob& shaft = shaftJobs[size_t(job.shaft)];
                const f32 length = sp.farRadius * 1.05f, width = std::tan(sp.bigAlpha * 1.05f) * length;
                const Gear::Vec3 scaled[3] = {axes[0] * width, axes[1] * length, axes[2] * width};

                for (int r = 0; r < 3; r++)
                    shaft.world[r * 4] = scaled[r].x, shaft.world[r * 4 + 1] = scaled[r].y,
                                    shaft.world[r * 4 + 2] = scaled[r].z;
                copyMatrix(job.viewProj, shaft.lightProj);
            }
        }
    }
}

// Whether the view's lists hold a shadowed spot: a light too dark at load, or hidden by its object, has
// render mask 0 here and draws no map (0x4B3F30 walks the lists), until it is switched on again.
bool Renderer::Impl::shadowLightCollected(const ShadowJob& s) const {
    return s.light >= lightRenderMask.size() || (lightRenderMask[s.light] & 0xC000) != 0;
}

void Renderer::Impl::lightSwitchedOn(size_t index) {
    for (ShadowJob& s : shadowJobs) {
        if (s.light != index || !s.resolution) continue;
        s.redraw = true;
        shadowsDirty = true;
    }
}

void Renderer::Impl::updateShadowLevels(Gear::Vec3 camera) {
    for (ShadowJob& s : shadowJobs) {
        const f32 d = Gear::length(camera - s.position);
        const f32 f = s.lodDist > 0 ? (2.0f * s.lodDist - d) / s.lodDist : -1.0f;
        f32 fade = 1;
        int level = s.maxLevel;

        if (!(f >= 0)) {
            fade = 0, level = -1;
        } else if (f < 1) {
            fade = f;
            if (level > 0) level--;
        }

        const u32 resolution = level < 0 ? 0 : std::min(256u << std::min(level, 2), kShadowSize);
        if (resolution != s.resolution) {
            s.resolution = resolution;
            s.redraw = resolution != 0;
            shadowsDirty |= s.redraw;
        }

        s.fade = fade;
        GpuLight& g = lights[s.light];
        g.color[3] = fade;
        g.normalAtt[1] = f32(resolution);
        if (s.shaft >= 0) {
            ShaftJob& j = shaftJobs[size_t(s.shaft)];
            for (int c = 0; c < 4; c++) j.color[c] = s.shaftColor[c] * fade;
            j.lightPos[3] = f32(resolution);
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
    for (ShadowJob& s : shadowJobs) {
        if (!s.resolution || !shadowLightCollected(s)) continue;
        LyN::K3D::SectorView view;
        if (sectors)
            sectorSystem->traverse(LyN::K3D::SectorCamera::fromViewProj(s.viewProj, s.position, s.zNear, s.zFar), view);

        // FNV-1a over the kept casters' positions in their lists, and their LOD levels shown
        u64 h = 0xcbf29ce484222325ull;
        auto add = [&](u64 v) { h = (h ^ v) * 0x100000001b3ull; };

        // A kept caster that a level object's placement moved since this map last looked (a door, an animated
        // prop) is drawn somewhere else: the map redraws; one that is not kept changes nothing in it
        bool moved = false;
        auto keep = [&](const DrawItem& d, size_t i) {
            if (!casterKept(d, view)) return;
            add(i * 2 + (lodShown(d) ? 1 : 0));
            moved |= d.placedAt > s.placementSeen;
        };

        for (size_t i = 0; i < shadowSolid.size(); i++) keep(shadowSolid[i], i);
        add(~0ull);
        for (size_t i = 0; i < shadowMasked.size(); i++) keep(shadowMasked[i], i);
        add(~0ull);
        for (size_t i = 0; i < shadowSfx.size(); i++) keep(shadowSfx[i].item, i);
        s.placementSeen = placementSeq;
        if (h != s.casterSignature || moved) {
            s.casterSignature = h;
            if (s.resolution) s.redraw = true, shadowsDirty = true;
        }

        s.sectors = std::move(view);
    }
}

namespace {

// A 64-bit hash of bytes, mixed into `h`, a word at a time (the tail zero-padded)
u64 hashBytes(u64 h, const void* data, size_t length) {
    const u8* bytes = static_cast<const u8*>(data);
    auto mix = [&](u64 word) {
        h = (h ^ word) * 0xBF58476D1CE4E5B9ull;
        h ^= h >> 31;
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

    return h;
}

template <typename T>
u64 hashValue(u64 h, const T& value) {
    return hashBytes(h, &value, sizeof(value));
}

}  // namespace

// Everything a run-time caster's draw into a spot shadow map reads (renderShadowMaps; the shaders
// lighting/shadowMap.metal): the draw's mesh, part and material (the mask's texture and threshold), its constants
// (the whole block: the model matrix the vertices take, the rest conservatively), its cull mode and depth range, and
// the bone palette's bytes. A caster whose hash is the one it had when a map was drawn draws the same thing again.
u64 Renderer::Impl::shadowItemHash(const DrawItem& d) const {
    u64 h = 0xCBF29CE484222325ull;
    h = hashValue(h, d.mesh);
    h = hashValue(h, d.part);
    h = hashValue(h, d.material);
    h = hashValue(h, d.material ? (__bridge const void*)d.material->diffuse : nullptr);
    h = hashValue(h, d.cull);
    h = hashValue(h, d.spotShadow);
    h = hashValue(h, d.maxZ);
    h = hashValue(h, d.paletteBytes);
    h = hashBytes(h, &d.uniforms, sizeof(d.uniforms));
    if (d.palette) h = hashBytes(h, d.palette.contents, std::min<size_t>(d.paletteBytes, d.palette.length));

    return h;
}

// A SplashRabbids caster's draw (renderShadowMaps): its mesh, its constants (the block ZOnly_vs_Main reads: every
// field but the ones of the camera's view, the lighting's precomputed light and the lightmap's scale, which no
// caster shader reads), which of the shaders and whether the mask's, its texture, and the global clock when its
// noise moves the vertices with it (ZOnly_vs_Main's own shader only).
u64 Renderer::Impl::shadowSfxHash(const SfxCaster& c) const {
    const DrawItem& d = c.item;
    const SfxMaterial& m = *d.material->sfx;
    SfxUniforms u = sfxUniforms(m, d.uniforms, ForwardLights{}, false);

    std::fill(std::begin(u.modelViewProj), std::end(u.modelViewProj), 0.0f);
    std::fill(std::begin(u.sh), std::end(u.sh), 0.0f);
    std::fill(std::begin(u.lmScale), std::end(u.lmScale), 0.0f);
    std::fill(std::begin(u.lmOffset), std::end(u.lmOffset), 0.0f);
    u64 h = 0xCBF29CE484222325ull;
    h = hashValue(h, d.mesh);
    h = hashValue(h, d.part);
    h = hashValue(h, d.cull);
    h = hashValue(h, c.mode);
    h = hashValue(h, d.material->shadowMask);
    h = hashValue(h, (__bridge const void*)m.diffuse);
    h = hashBytes(h, &u, sizeof(u));
    if (c.mode == 0 && (u.features[0] & (Sfx::kNoiseX | Sfx::kNoiseY | Sfx::kNoiseZ))) h = hashValue(h, globalTime);

    return h;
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
    static const bool all = Gear::switchGet("ZD_SHADOW_REDRAW_ALL") != nullptr;
    itemShadowSolidHash.resize(itemShadowSolid.size());
    itemShadowMaskedHash.resize(itemShadowMasked.size());
    for (size_t i = 0; i < itemShadowSolid.size(); i++) itemShadowSolidHash[i] = shadowItemHash(itemShadowSolid[i]);
    for (size_t i = 0; i < itemShadowMasked.size(); i++) itemShadowMaskedHash[i] = shadowItemHash(itemShadowMasked[i]);
    shadowSfxHashes.assign(shadowSfx.size(), 0);
    for (size_t i = 0; i < shadowSfx.size(); i++)
        if (lodShown(shadowSfx[i].item)) shadowSfxHashes[i] = shadowSfxHash(shadowSfx[i]);
    const bool casters = !shadowSfx.empty() || !itemShadowSolid.empty() || !itemShadowMasked.empty();
    for (size_t slice = 0; slice < shadowJobs.size(); slice++) {
        ShadowJob& s = shadowJobs[slice];
        if (!s.resolution || !shadowLightCollected(s)) continue;  // (drawn by renderShadowMaps only when it is)

        // Its camera and bias, the texture it is drawn into, and which run-time casters it keeps (the draw's own
        // test, sectorVisible against the map's sectors) with theirs
        u64 h = 0x6A09E667F3BCC909ull;
        h = hashValue(h, slice);
        h = hashValue(h, (__bridge const void*)shadowMaps);
        h = hashBytes(h, s.viewProj.m, sizeof(s.viewProj.m));
        h = hashValue(h, s.position);
        h = hashValue(h, s.resolution);
        h = hashValue(h, s.biasTexels);
        for (size_t i = 0; i < itemShadowSolid.size(); i++)
            if (sectorVisible(itemShadowSolid[i], s.sectors)) h = hashValue(hashValue(h, i), itemShadowSolidHash[i]);
        h = hashValue(h, ~0ull);
        for (size_t i = 0; i < itemShadowMasked.size(); i++)
            if (sectorVisible(itemShadowMasked[i], s.sectors)) h = hashValue(hashValue(h, i), itemShadowMaskedHash[i]);
        h = hashValue(h, ~1ull);
        for (size_t i = 0; i < shadowSfx.size(); i++)
            if (lodShown(shadowSfx[i].item) && casterKept(shadowSfx[i].item, s.sectors))
                h = hashValue(hashValue(h, i), shadowSfxHashes[i]);
        s.signature = h;
        if (casters && (all || !s.drawn || h != s.drawnSignature)) {
            s.redraw = true;
            shadowsDirty = true;
        }
    }
}

void Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer> cb, FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, cb);  // the palettes this frame made are free again once it completes
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        ShadowJob& s = shadowJobs[i];
        if (!s.redraw || !shadowLightCollected(s)) continue;  // (a light the lists leave out keeps its redraw)
        s.redraw = false;
        s.drawnSignature = s.signature;
        s.drawn = true;

        // The casters: the items whose sectors this map's traversal reached (updateShadowCasters)
        const LyN::K3D::SectorView& casters = s.sectors;
        if (debug.logSectors && sectorSystem && !sectorSystem->empty() && library) {  // ZD_LOG_SECTORS
            size_t kept = 0, all = 0;
            auto count = [&](const DrawItem& d) {
                if (!lodShown(d)) return;
                all++;
                kept += casterKept(d, casters);
            };

            for (const DrawItem& d : shadowSolid) count(d);
            for (const DrawItem& d : shadowMasked) count(d);
            for (const SfxCaster& c : shadowSfx) count(c.item);
            LOG_INFO("shadow map of %s: %s; %zu of %zu casters",
                     s.light < lightObjects.size() ? library->nameOf(lightObjects[s.light]).c_str() : "?",
                     sectorSystem->describe(s.sectors).c_str(), kept, all);
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture = shadowMaps;
        pass.depthAttachment.slice = i;
        pass.depthAttachment.loadAction = MTLLoadActionClear;
        pass.depthAttachment.storeAction = MTLStoreActionStore;
        pass.depthAttachment.clearDepth = 1.0;
        id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "shadow map");
        [enc setViewport:(MTLViewport){0, 0, double(s.resolution), double(s.resolution), 0, 1}];
        EncoderState& state = EncoderState::of(enc);  // (this pass's: every set on it goes through the cache)
        state.pipeline(shadow);
        state.depthStencil(depthWrite);
        state.cullMode(MTLCullModeNone);
        const f32 bias = s.biasTexels / f32(s.resolution);  // +0xD4 = +0xD8
        [enc setDepthBias:0.0f slopeScale:bias clamp:0.0f];
        ShadowUniforms u{};
        copyMatrix(s.viewProj, u.viewProj);
        u.light[0] = s.position.x, u.light[1] = s.position.y, u.light[2] = s.position.z;
        u.light[3] = 15.0f * bias;
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];

        // The casters (see the draw list build): depth batches and the flagged materials'
        // solid layers, then the alpha-tested ones, then the SplashRabbids ones with their own
        // shader or a mask
        for (const DrawItem& d : shadowSolid)
            if (lodShown(d) && casterKept(d, casters)) drawItem(enc, d, stats, false);
        state.pipeline(shadowMask);
        state.fragmentSampler(sampler, 0);
        for (const DrawItem& d : shadowMasked)
            if (lodShown(d) && casterKept(d, casters)) drawItem(enc, d, stats, true);

        // The run-time objects' visuals that cast (visual_items.mm; the first-person body's lower
        // body while it shows), skinned with this frame's palettes
        // (ZD_LOG_ITEMS: whether this map keeps each of them: one of their sectors reached from
        // the camera with their sphere inside the volume it's seen through, the map's frustum)
        auto logCaster = [&](const DrawItem& d, bool kept, const char* how) {
            if (debug.logItems.empty() || !logItem(d.objectKey)) return;
            LOG_INFO("shadow map of %s (%u texels): item %s part %td (%s) %s",
                     library && s.light < lightObjects.size() ? library->nameOf(lightObjects[s.light]).c_str() : "?",
                     s.resolution, library ? library->nameOf(d.objectKey).c_str() : "?", d.part - d.mesh->parts.data(),
                     how, kept ? "drawn" : "culled");
        };

        for (const DrawItem& d : itemShadowSolid) {
            const bool kept = sectorVisible(d, casters);
            logCaster(d, kept, d.spotShadow == 1 ? "depth batch" : "solid");
            if (!kept) continue;
            state.pipeline(d.palette ? shadowSkinned : shadow);
            drawVisualItem(enc, d, stats, false, s.resolution, s.resolution);
        }

        for (const DrawItem& d : itemShadowMasked) {
            const bool kept = sectorVisible(d, casters);
            logCaster(d, kept, "masked");
            if (!kept) continue;
            state.pipeline(d.palette ? shadowMaskSkinned : shadowMask);
            drawVisualItem(enc, d, stats, true, s.resolution, s.resolution);
        }

        if (!shadowSfx.empty()) {
            state.pipeline(shadowSfxPass);
            SfxShadowUniforms su{};
            std::copy(u.viewProj, u.viewProj + 16, su.viewProj);
            std::copy(u.light, u.light + 4, su.light);
            su.time[0] = globalTime;
            for (const SfxCaster& c : shadowSfx) {
                const DrawItem& d = c.item;
                if (!lodShown(d) || !casterKept(d, casters)) continue;
                const SfxMaterial& m = *d.material->sfx;
                su.mode[0] = c.mode;
                su.mode[1] = d.material->shadowMask ? 1 : 0;  // 0x5A7E40 with a mask: its pixel shader too
                const SfxUniforms fu = sfxUniforms(m, d.uniforms, ForwardLights{}, false);
                [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
                [enc setFragmentBytes:&su length:sizeof(su) atIndex:1];
                [enc setVertexBytes:&fu length:sizeof(fu) atIndex:2];
                state.fragmentTexture(m.diffuse ? m.diffuse : white, 0);
                drawIndexedCached(enc, d, stats);
            }
        }

        [enc endEncoding];
    }

    shadowsDirty = false;
}

// The view's sun: the type-9 light (pt_Sun) 0x4AEF60 draws when it's the one the view took as it
// collected its lights (0x505A40), its shadow cascades (0x49DA40) drawn into the sun shadow buffer
// (0x4B3F30 -> 0x4B3A90 -> 0x4B4570), and its screen shadow mask (0x4B0330 -> 0x4AFB60 -> 0x4B5550).
// The lighting adds it per pixel (lighting/deferredLight.metal sunLight). The one shipped sun that
// renders is Front Gates' SUN_Thunder, which the thunder script shows and drives through a strike
// (docs/gameplay/weather.md 6).
namespace {

// An axis (row) of a placed light's matrix: 0x506E10's +0x20 X, +0x30 Y, +0x40 Z; the matrix holds
// them as its columns (core::Mat4::fromRowAxes)
Gear::Vec3 row(const Gear::Mat4& m, int axis) { return {m.m[axis * 4], m.m[axis * 4 + 1], m.m[axis * 4 + 2]}; }

// 0x49DA40's rounding of a cascade's centre to its texels: truncated, then one less below zero
// (so an exact negative integer goes one further, as there)
f32 texelFloor(f32 v) {
    f32 t = f32(i32(v));
    if (v < 0.0f) t -= 1.0f;
    return t;
}

// 0x49DA40's lerps clamp the fraction to 0..1
f32 clamp01(f32 t) { return t < 0.0f ? 0.0f : (1.0f - t < 0.0f ? 1.0f : t); }

// DAT_00C6B084: which of the cascades not redrawn every frame takes this frame's turn
constexpr u8 kRotation[16] = {0, 1, 0, 2, 0, 1, 0, 3, 0, 1, 0, 2, 0, 1, 0, 4};

}  // namespace

// The view's sun this frame. The view collects a light (0x4A93C0 -> 0x505630) when it's in one of
// its lists (render mask 0x4000 or 0x8000), bright enough (0x506EB0: luminance x |multiplier| >=
// 1/255) and in a sector it reaches; as each is added, 0x505A40 makes a sun the view's when the view
// has none yet or the one it has lacks flag 2. 0x4AEF60 draws it (case 9) from the deferred list.
// [I] The candidates are taken in the scene's order then the items', where the view collects
// sector by sector (0x4A2230); only SUN_Thunder renders in the shipped data.
void Renderer::Impl::pickSun(const Camera& cam) {
    sun.drawn = sun.shadowed = false;
    sun.consts = {};
    std::vector<SunCandidate> items;
    for (const LyN::K3D::LightItem& item : lightItems)
        if (item.placed.light && item.placed.light->type == LyN::K3D::LightType::Sun)
            items.push_back({item.placed, item.multiplier, item.flags, true});
    const SunCandidate* chosen = nullptr;
    auto consider = [&](const SunCandidate& c) {
        const LyN::K3D::Light& l = *c.placed.light;
        if (!c.visible || !(l.editableRenderMask & 0xC000)) return;
        if (!viewSees(l.viewportVisibility)) return;  // the view's masks (0x47D820, its +0x1C from 0x505910)
        const Gear::Vec3 rgb = l.rgb();
        if ((0.299f * rgb.x + 0.587f * rgb.y + 0.114f * rgb.z) * std::fabs(c.multiplier) < 1.0f / 255.0f) return;
        if (!sectorView.sees(c.placed.sectors)) return;  // a sun's volume is infinite: sector 0
        if (!chosen || !(chosen->flags & 2)) chosen = &c;
    };

    for (const SunCandidate& c : sceneSuns) consider(c);
    for (const SunCandidate& c : items) consider(c);
    if (!chosen || !(chosen->placed.light->editableRenderMask & 0x4000)) return;
    sun.light = *chosen;
    sun.drawn = true;
    const LyN::K3D::Light& l = *sun.light.placed.light;

    // 0x4B0330: c0 the light's +0x30 (its Y axis, unnormalised) in view space, c1 the colour
    // (0xB60270, bytes / 255; 0x5B0720 leaves it, device flag 0x80 being off on PC) x |multiplier|,
    // blend 6 (subtractive) for a negative one
    const Gear::Vec3 dir = row(sun.light.placed.transform, 1);
    const Gear::Vec3 rgb = l.rgb();
    const f32 intensity = std::fabs(sun.light.multiplier);

    sun.consts.dir[0] = dir.x, sun.consts.dir[1] = dir.y, sun.consts.dir[2] = dir.z, sun.consts.dir[3] = 1.0f;
    sun.consts.color[0] = rgb.x * intensity, sun.consts.color[1] = rgb.y * intensity,
    sun.consts.color[2] = rgb.z * intensity;
    sun.consts.color[3] = 1.0f;
    sun.consts.flags[0] = sun.light.flags;

    // 0x4B0710: with no +0x3E0 (only constructors write it, to 0) and the view-space z below
    // -0.70710677, tech_SunStencil marks the pixels facing the light and only they are lit
    sun.consts.flags[1] = Gear::dot(dir, cam.forward()) < -0.70710677f ? 1u : 0u;
    sun.consts.flags[3] = sun.light.multiplier < 0.0f ? 1u : 0u;

    // 0x4B0330: shadowed when flag 0x40 is set (the view's sun is this one); 0x4B3F30 draws the
    // buffer only for a sun with cascades (pt_Sun +0). [I] pt_Sun +3 = 1 (a sun without cascades,
    // 0x4B3BF0's zeroed constants and 0x4B5230's other define) isn't mirrored: no shipped sun has it.
    sun.shadowed = (sun.light.flags & LyN::K3D::LightFlags::kCastShadows) && l.sunCascades != 0 && l.sunMode != 1 &&
                   !Gear::switchGet("ZD_NO_SHADOWS");
    sun.consts.flags[2] = sun.shadowed ? 1u : 0u;
}

// 0x49DA40 (from 0x49D670 for a sun's buffer, before its casters are collected), then the mask's
// constants (0x4B3BF0). The camera is the view's (DAT_00D93F54 +0x40: X right, -Z, Y forward rows;
// camera +0x84 the vertical field of view, +0x118 the near plane). Each cascade covers a slice of
// the view frustum between pt_Sun +4 (f_MaxShadowDist) x its splits, seen down the light's Y axis
// in an orthographic box: square, 1.1 x the slice's longer diagonal, its centre snapped to texels,
// its depth range the light volume's half-diagonal around its centre's z.
void Renderer::Impl::setupSunShadow(const Camera& cam, f32 aspect) {
    const LyN::K3D::Light& l = *sun.light.placed.light;
    const Gear::Mat4& m = sun.light.placed.transform;
    const Gear::Vec3 lx = row(m, 0), ly = row(m, 1), lz = row(m, 2);
    const Gear::Vec3 lp{m.m[12], m.m[13], m.m[14]};

    // The light's view (0x506E10's rows X, Z, Y and the position, inverted): x along X, y along Z,
    // depth along Y
    Gear::Mat4 view;
    const Gear::Vec3 axes[3] = {lx, lz, ly};
    for (int r = 0; r < 3; r++) {
        view.at(r, 0) = axes[r].x, view.at(r, 1) = axes[r].y, view.at(r, 2) = axes[r].z;
        view.at(r, 3) = -Gear::dot(axes[r], lp);
    }

    const u32 n = std::min<u32>(l.sunCascades, 4);
    sun.cascadeCount = n;
    const f32 W = f32(kSunShadowWidth), H = f32(kSunShadowHeight);
    const f32 invW = 1.0f / W, invH = 1.0f / H;
    const f32 maxDist = l.sunMaxShadowDist;

    // The slices' corners: the frustum at f_MaxShadowDist, and at the near plane by the fraction
    const Gear::Vec3 r0 = cam.right(), fwd = cam.forward();
    const Gear::Vec3 r1 = Gear::cross(r0, fwd) * -1.0f;  // the camera matrix's second row, -Z
    const f32 halfH = std::tan(cam.fovY * 0.5f) * maxDist, halfW = aspect * halfH;
    const Gear::Vec3 centre = cam.position + fwd * maxDist;
    const Gear::Vec3 far[4] = {centre - r1 * halfH - r0 * halfW, centre - r0 * halfW + r1 * halfH,
                               centre + r0 * halfW - r1 * halfH, centre + r0 * halfW + r1 * halfH};
    const f32 nearFrac = clamp01(clipNear / maxDist);
    Gear::Vec3 nearC[4];

    for (int c = 0; c < 4; c++) nearC[c] = cam.position + (far[c] - cam.position) * nearFrac;

    // The splits: 1 at the far end, each earlier one f_CascadeFactor x f_CascadeVP x the next, 0 at the near plane
    f32 split[5] = {};
    split[n] = 1.0f;
    for (i32 i = i32(n) - 1, k = 0; i > 0; i--, k++)
        split[i] = l.sunCascadeFactor * l.sunCascadeSplit[k] * split[i + 1];
    split[0] = 0.0f;

    // Which cascades are redrawn (+0x6C): the first min(+1, n) - 1 every frame, then one of the
    // others in turn (DAT_00C6B084), while the device's +0x1300 is below 2 and the buffer's flag
    // 0x80000 is clear; the first frame of the buffer (0x49C700 sets 0x80000) redraws them all.
    const bool fresh = !sun.map;
    if (fresh) {
        for (u32 i = 0; i < 4; i++) sun.update[i] = true;
    } else {
        u32 every = std::min<u32>(n, l.sunEveryFrame);
        if (every == 0) every = 1;
        const u32 fixed = every - 1, rest = n - fixed;
        for (u32 i = 0; i < 4; i++) sun.update[i] = i < fixed;
        if (rest) {
            const u32 period = 1u << (rest - 1);
            sun.update[fixed + kRotation[sun.rotation % period]] = true;
            sun.rotation = (sun.rotation + 1) % period;
        }
    }

    // The depth range: the light volume's centre z +/- its half-diagonal
    const Gear::Vec3 vc = (l.sunVolumeMin + l.sunVolumeMax) * 0.5f;
    const f32 reach = Gear::length(l.sunVolumeMax - vc);
    const f32 zNear = vc.z - reach, zFar = vc.z + reach;

    // The caster bias's texel scale: pt bAD (0x4A0330) / 64, squared
    const f32 biasScale = (f32(l.bAD) / 64.0f) * (f32(l.bAD) / 64.0f);
    for (u32 i = 0; i < n; i++) {
        SunCascade& c = sun.cascades[i];
        c.viewportY = i * kSunShadowWidth;  // +0xC4: the viewports stacked down the atlas
        if (!sun.update[i]) continue;

        // ortho NDC -> atlas (+0x80, +0x94, +0xB0, +0xB4)
        c.texScale[0] = W * 0.5f * invW;
        c.texScale[1] = W * -0.5f * invH;
        c.texOffset[0] = (W * 0.5f + 0.0f) * invW;
        c.texOffset[1] = (W * 0.5f + f32(c.viewportY)) * invH;
        c.sizeThreshold = (split[i + 1] - split[i]) * l.sunThresholdFarCulling * maxDist;
        if (Gear::switchGet("ZD_LOG_SUN_CULL"))
            LOG_INFO("sun cascade %u: casters under view distance %.2f left out (f_ThresholdFarCulling %.3f)", i,
                     c.sizeThreshold / objectDistanceScale, l.sunThresholdFarCulling);
        c.view = view;

        // The slice's eight corners in the light's view: its near quad, then its far one
        Gear::Vec3 p[8];
        for (int k = 0; k < 8; k++) {
            const f32 t = clamp01(split[i + (k >> 2)]);
            p[k] = view.transformPoint(nearC[k & 3] + (far[k & 3] - nearC[k & 3]) * t);
        }

        f32 minX = p[0].x, maxX = p[0].x, minY = p[0].y, maxY = p[0].y;
        for (int k = 1; k < 8; k++) {
            minX = std::min(minX, p[k].x), maxX = std::max(maxX, p[k].x);
            minY = std::min(minY, p[k].y), maxY = std::max(maxY, p[k].y);
        }

        const f32 diag = std::max(Gear::length(p[4] - p[3]), Gear::length(p[4] - p[7]));
        const f32 texel = invW * diag * 1.1f, half = diag * 1.1f * 0.5f;
        const f32 cx = texelFloor((maxX + minX) * 0.5f * (1.0f / texel));
        const f32 cy = texelFloor((maxY + minY) * 0.5f * (1.0f / texel));

        c.left = texel * cx - half, c.right = texel * cx + half;
        c.bottom = texel * cy - half, c.top = texel * cy + half;
        c.zNear = zNear, c.zFar = zFar;

        // The bias (+0xD4, +0xD8, +0xDC): cascade 0's texel x the light's bias scale x the
        // cascade's factors (cascade 0's extent for every cascade, as there)
        const SunCascade& c0 = sun.cascades[0];
        const f32 texel0 = std::max(c0.right - c0.left, c0.top - c0.bottom) / W * biasScale;
        c.biasBase = l.sunBiasBase[i] * texel0;
        c.biasSlope = l.sunBiasSlope[i] * texel0;
        c.biasDist = l.sunBiasDist[i] * 0.02f;

        // +0x10C..+0x118: the ortho projection with the atlas scale and offset
        c.projScale[0] = 2.0f / (c.right - c.left) * c.texScale[0];
        c.projScale[1] = c.texScale[1] * (2.0f / (c.top - c.bottom));
        c.projOffset[0] = c.texScale[0] * ((c.right + c.left) / (c.left - c.right)) + c.texOffset[0];
        c.projOffset[1] = c.texScale[1] * ((c.top + c.bottom) / (c.bottom - c.top)) + c.texOffset[1];

        // The casters' camera (0x4B4290 -> 0xB63A40, D3D's off-centre ortho, depth 0..1)
        Gear::Mat4 proj;
        proj.at(0, 0) = 2.0f / (c.right - c.left);
        proj.at(0, 3) = (c.left + c.right) / (c.left - c.right);
        proj.at(1, 1) = 2.0f / (c.top - c.bottom);
        proj.at(1, 3) = (c.top + c.bottom) / (c.bottom - c.top);
        proj.at(2, 2) = 1.0f / (c.zFar - c.zNear);
        proj.at(2, 3) = c.zNear / (c.zNear - c.zFar);
        c.viewProj = proj * c.view;

        // [I] The cascade's hull planes (+0x60, the collection's volume, 0xB72F10 / 0xB72650) aren't
        // mirrored: its box is the volume. The casters' least view distance (+0x11C) is applied below.
        if (sectorSystem && debug.sectors && !sectorSystem->empty())
            sectorSystem->traverse(LyN::K3D::SectorCamera::fromViewProj(c.viewProj, lp, c.zNear, c.zFar), c.sectors);
        else
            c.sectors = LyN::K3D::SectorView{};
    }

    // 0x4B3BF0: PS_SunShadowConsts. f44_ToLightSpace is the view inverse x the buffer's matrix,
    // whose depth row 0x49DA40 last scaled to 0..1 over the last cascade's range; here from world
    // space.
    SunShadowConsts& s = sun.shadow;
    s = {};
    const SunCascade& last = sun.cascades[n ? n - 1 : 0];
    const f32 range = last.zFar - last.zNear;
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 4; k++) s.toLightSpace[r][k] = view.at(r, k);
    for (int k = 0; k < 4; k++) s.toLightSpace[2][k] /= range;
    s.toLightSpace[2][3] += last.zNear / (last.zNear - last.zFar);
    for (u32 i = 0; i < 4; i++) {
        const SunCascade& c = sun.cascades[i];
        s.projScale[i / 2][(i % 2) * 2] = c.projScale[0], s.projScale[i / 2][(i % 2) * 2 + 1] = c.projScale[1];
        s.vpOffset[i / 2][(i % 2) * 2] = c.projOffset[0], s.vpOffset[i / 2][(i % 2) * 2 + 1] = c.projOffset[1];
        f32* centreOffset = i < 2 ? s.vpOffset12 : s.vpOffset34;  // +0x104, +0x108: -(the viewport's centre)
        centreOffset[(i % 2) * 2] = -c.texOffset[0], centreOffset[(i % 2) * 2 + 1] = -c.texOffset[1];
    }

    s.vpValidMad[0] = (invW * 4.0f + 1.0f) * -6.6666665f;
    s.vpValidMad[1] = (invH * 4.0f + 1.0f) * -26.666666f;
    s.vpValidMad[2] = 3.3333333f;
    s.vpValidMad[3] = f32(l.sunFarShadow) * 0.003921569f;

    // The jitter: the Rabbids project (DAT_00D935F8 = 1, 0x4628E0) zeroes JitteringConst1, so the
    // four taps sit on a fixed grid a texel apart
    s.jittering2[2] = invW * -1.0f, s.jittering2[3] = invH * -1.0f;

    // 0x4B5230: SUN_SHADOW_2 / 3_VIEWPORTS by the cascade count, else 4
    s.viewports[0] = (n == 2 || n == 3) ? n : 4;
}

// The sun buffer's cascades (0x4B3F30 -> 0x4B3A90 per cascade redrawn, 0x4B4570 -> 0x4B4720): the
// viewport's depth cleared to 1, then the casters the cascade's collection kept, with the ortho
// bias (0x4B4290's +0x50.. block -> 0x5A8770: c9 = (+0xD4 x 5, 1, 0, +0xDC x 0.2) and a slope-scaled
// depth bias of +0xD8 x 500, each x the per-draw factor, taken as 1 as for the spots). The casters
// are the spot maps' lists (renderShadowMaps).
void Renderer::Impl::renderSunShadowMap(id<MTLCommandBuffer> cb, const Camera& cam, FrameStats& stats) {
    const bool fresh = !sun.map;
    if (fresh) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kShadowFormat
                                                                                     width:kSunShadowWidth
                                                                                    height:kSunShadowHeight
                                                                                 mipmapped:NO];

        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModePrivate;
        sun.map = [device newTextureWithDescriptor:d];
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.depthAttachment.texture = sun.map;
    pass.depthAttachment.loadAction = fresh ? MTLLoadActionClear : MTLLoadActionLoad;
    pass.depthAttachment.clearDepth = 1.0;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "sun shadow map");
    [enc setCullMode:MTLCullModeNone];
    const Gear::Vec3 fwd = cam.forward();
    const Gear::Vec3 dir = row(sun.light.placed.transform, 1);
    for (u32 i = 0; i < sun.cascadeCount; i++) {
        const SunCascade& c = sun.cascades[i];
        if (!sun.update[i]) continue;
        [enc setViewport:(MTLViewport){0, double(c.viewportY), double(kSunShadowWidth), double(kSunShadowWidth), 0, 1}];
        [enc setRenderPipelineState:sunClearPass];
        [enc setDepthStencilState:depthAlwaysWrite];
        [enc setDepthBias:0.0f slopeScale:0.0f clamp:0.0f];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc setDepthStencilState:depthWrite];
        [enc setDepthBias:0.0f slopeScale:c.biasSlope * 500.0f clamp:0.0f];
        ShadowUniforms u{};
        copyMatrix(c.viewProj, u.viewProj);
        u.ortho[0] = dir.x, u.ortho[1] = dir.y, u.ortho[2] = dir.z, u.ortho[3] = 1.0f;

        // f4_WorldUserView_TransformZ_Pos: the player's camera's view depth
        u.cameraZ[0] = fwd.x, u.cameraZ[1] = fwd.y, u.cameraZ[2] = fwd.z, u.cameraZ[3] = -Gear::dot(fwd, cam.position);
        u.bias[0] = c.biasBase * 5.0f;
        u.bias[1] = 1.0f;
        u.bias[3] = c.biasDist * 0.2f;
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        const Frustum frustum(c.viewProj);
        auto kept = [&](const DrawItem& d) {
            if (!casterKept(d, c.sectors)) return false;

            // 0x4A2230 (0x47D820): a sector's items are sorted by view distance and those below the cascade's
            // least (+0x11C, view +0x2D4) / the view's scale (+0x2F0) are left out; the cascade's collection
            // has flag 0x11, so no item's own far distance applies (the view is orthographic: the scale is the
            // settings' +0xE0 / 100)
            if (debug.viewDistances && d.viewDistance < c.sizeThreshold / objectDistanceScale) return false;

            return !c.sectors.everything || frustum.overlaps(d.center, d.radius);
        };

        [enc setRenderPipelineState:shadow];
        for (const DrawItem& d : shadowSolid)
            if (lodShown(d) && kept(d)) drawItem(enc, d, stats, false);
        [enc setRenderPipelineState:shadowMask];
        [enc setFragmentSamplerState:sampler atIndex:0];
        for (const DrawItem& d : shadowMasked)
            if (lodShown(d) && kept(d)) drawItem(enc, d, stats, true);
        for (const DrawItem& d : itemShadowSolid) {
            if (!kept(d)) continue;
            [enc setRenderPipelineState:d.palette ? shadowSkinned : shadow];
            drawVisualItem(enc, d, stats, false, kSunShadowWidth, kSunShadowWidth, c.viewportY);
        }

        for (const DrawItem& d : itemShadowMasked) {
            if (!kept(d)) continue;
            [enc setRenderPipelineState:d.palette ? shadowMaskSkinned : shadowMask];
            drawVisualItem(enc, d, stats, true, kSunShadowWidth, kSunShadowWidth, c.viewportY);
        }

        if (!shadowSfx.empty()) {
            [enc setRenderPipelineState:shadowSfxPass];
            SfxShadowUniforms su{};
            std::copy(u.viewProj, u.viewProj + 16, su.viewProj);
            std::copy(u.ortho, u.ortho + 4, su.ortho);
            std::copy(u.cameraZ, u.cameraZ + 4, su.cameraZ);
            std::copy(u.bias, u.bias + 4, su.bias);
            su.time[0] = globalTime;
            for (const SfxCaster& sc : shadowSfx) {
                const DrawItem& d = sc.item;
                if (!lodShown(d) || !kept(d)) continue;
                const SfxMaterial& sm = *d.material->sfx;
                su.mode[0] = sc.mode;
                su.mode[1] = d.material->shadowMask ? 1 : 0;
                const SfxUniforms fu = sfxUniforms(sm, d.uniforms, ForwardLights{}, false);
                [enc setVertexBytes:&su length:sizeof(su) atIndex:1];
                [enc setFragmentBytes:&su length:sizeof(su) atIndex:1];
                [enc setVertexBytes:&fu length:sizeof(fu) atIndex:2];
                [enc setFragmentTexture:sm.diffuse ? sm.diffuse : white atIndex:0];
                drawIndexed(enc, d, stats);
            }
        }
    }

    [enc endEncoding];
}

// The screen's sun shadow mask (0x4AFB60 -> 0x4B5550 -> 0x4B4AC0, tech_SunShadow_FilteringMediumDB)
// into RenderTargetID_DS2LightingShadow (0x4AEF60: the view's size, made while the view has a sun).
// [I] Drawn at full size everywhere; the original's quarter-size pass refined at its edges
// (0x4B4BA0) isn't mirrored, nor its format (taken as 8 bits).
void Renderer::Impl::encodeSunShadowMask(id<MTLCommandBuffer> cb, const FrameUniforms& fu, u32 w, u32 h) {
    if (!sun.mask || sun.mask.width != w || sun.mask.height != h) sun.mask = makeTarget(MTLPixelFormatR8Unorm, w, h);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = sun.mask;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "sun shadow mask");
    [enc setRenderPipelineState:sunMaskPass];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentBytes:&sun.shadow length:sizeof(sun.shadow) atIndex:2];
    [enc setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [enc setFragmentTexture:sun.map atIndex:1];
    [enc setFragmentSamplerState:shadowSampler atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

}  // namespace Host::Render
