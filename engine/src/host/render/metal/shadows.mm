// Spot shadow maps: their levels, the spinning lights' cameras, and the casters' draws.
#include "render/metal/renderer_impl.h"
#include "render/metal/encoder_state.h"

namespace render {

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
// slows down, which isn't modelled. Returns whether a light changed.
bool Renderer::Impl::updateSpinningLights(f32 time) {
    bool changed = false;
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
        core::Vec3 axes[3];
        for (int r = 0; r < 3; r++)
            axes[r] = sp.axes[0] * total[r * 3] + sp.axes[1] * total[r * 3 + 1] + sp.axes[2] * total[r * 3 + 2];
        axes[1] = core::normalize(axes[1]);
        axes[2] = core::normalize(axes[2]);
        axes[0] = core::normalize(axes[0]);
        GpuLight& g = lights[sp.light];
        g.direction[0] = axes[1].x, g.direction[1] = axes[1].y, g.direction[2] = axes[1].z;
        if (sp.shadow >= 0) {
            ShadowJob& job = shadowJobs[size_t(sp.shadow)];
            job.viewProj = job.proj * core::Mat4::lookAt(job.position, job.position + axes[1], axes[2]);
            copyMatrix(job.viewProj, g.shadowViewProj);
            if (job.resolution) job.redraw = true, shadowsDirty = true;
            if (job.shaft >= 0) {  // 0x5063D0 with the turned axes
                ShaftJob& shaft = shaftJobs[size_t(job.shaft)];
                const f32 length = sp.farRadius * 1.05f, width = std::tan(sp.bigAlpha * 1.05f) * length;
                const core::Vec3 scaled[3] = {axes[0] * width, axes[1] * length, axes[2] * width};
                for (int r = 0; r < 3; r++)
                    shaft.world[r * 4] = scaled[r].x, shaft.world[r * 4 + 1] = scaled[r].y, shaft.world[r * 4 + 2] = scaled[r].z;
                copyMatrix(job.viewProj, shaft.lightProj);
            }
        }
        changed = true;
    }
    return changed;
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

void Renderer::Impl::updateShadowLevels(core::Vec3 camera, bool changed) {
    for (ShadowJob& s : shadowJobs) {
        const f32 d = core::length(camera - s.position);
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
            changed = true;
        }
        if (fade != s.fade) s.fade = fade, changed = true;
        GpuLight& g = lights[s.light];
        g.color[3] = fade;
        g.normalAtt[1] = f32(resolution);
        if (s.shaft >= 0) {
            ShaftJob& j = shaftJobs[size_t(s.shaft)];
            for (int c = 0; c < 4; c++) j.color[c] = s.shaftColor[c] * fade;
            j.lightPos[3] = f32(resolution);
        }
    }
    if (changed && !lights.empty())
        lightBuffer = [device newBufferWithBytes:lights.data() length:lights.size() * sizeof(GpuLight)
                                         options:MTLResourceStorageModeShared];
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
        k3d::SectorView view;
        if (sectors) sectorSystem->traverse(k3d::SectorCamera::fromViewProj(s.viewProj, s.position, s.zNear, s.zFar), view);
        u64 h = 0xcbf29ce484222325ull;  // FNV-1a over the kept casters' positions in their lists
        auto add = [&](u64 v) { h = (h ^ v) * 0x100000001b3ull; };
        for (size_t i = 0; i < shadowSolid.size(); i++) if (casterKept(shadowSolid[i], view)) add(i);
        add(~0ull);
        for (size_t i = 0; i < shadowMasked.size(); i++) if (casterKept(shadowMasked[i], view)) add(i);
        add(~0ull);
        for (size_t i = 0; i < shadowSfx.size(); i++) if (casterKept(shadowSfx[i].item, view)) add(i);
        if (h != s.casterSignature) {
            s.casterSignature = h;
            if (s.resolution) s.redraw = true, shadowsDirty = true;
        }
        s.sectors = std::move(view);
    }
}

void Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer> cb, FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, cb);  // the palettes this frame made are free again once it completes
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        ShadowJob& s = shadowJobs[i];
        if (!s.redraw || !shadowLightCollected(s)) continue;  // (a light the lists leave out keeps its redraw)
        s.redraw = false;
        // The casters: the items whose sectors this map's traversal reached (updateShadowCasters)
        const k3d::SectorView& casters = s.sectors;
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
                     s.resolution, library ? library->nameOf(d.objectKey).c_str() : "?", d.part - d.mesh->parts.data(), how,
                     kept ? "drawn" : "culled");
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

}  // namespace render
