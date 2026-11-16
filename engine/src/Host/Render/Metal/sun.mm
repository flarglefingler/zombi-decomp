// The view's sun: the type-9 light (pt_Sun) 0x4AEF60 draws when it's the one the view took as it
// collected its lights (0x505A40), its shadow cascades (0x49DA40) drawn into the sun shadow buffer
// (0x4B3F30 -> 0x4B3A90 -> 0x4B4570), and its screen shadow mask (0x4B0330 -> 0x4AFB60 -> 0x4B5550).
// The lighting adds it per pixel (lighting/deferredLight.metal sunLight). The one shipped sun that
// renders is Front Gates' SUN_Thunder, which the thunder script shows and drives through a strike
// (docs/gameplay/weather.md 6).
#include "Render/Metal/renderer_impl.h"

#include <algorithm>
#include <cmath>
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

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
