// K3D_material_Projector's draw (shaders/material/ProjectorMaterial.metal): a run-time item's Projector
// layer with projections (a material animation instance's, K3D/MaterialAnimation/MaterialAnimationProjector.h), drawn in the
// forward pass with the transparent list (its pass mask, 0x4FE890: 0x808088, 0x20808088 lit, with a
// projection or FORCE_PROJECTION, else nothing), never into the spot shadow maps (vt+0x2C 0x54A8B0
// excludes pass 2). docs/formats/material.md, Projector; docs/gameplay/gore.md 7.2.
#include "Render/Metal/renderer_impl.h"

namespace Host::Render {

// The draw setup 0x4FDDB0's defines and textures: the diffuse (slot 0, +0x54) when it has a texture and
// is enabled (USE_DIFFUSE), else Internal/White; the normal map (slot 1, +0x70) when it has a texture, is
// enabled and the layer is lit (flags 0x30: USE_BUMP_TEXTURE, USE_NORMALMAP_BC5 for a BC5 map, format
// byte 0x20), else the default; USE_UV_TRANSFORM when the UV mapper transforms (0x5A5190); the flags'
// defines (DIST_FADE 1, ANGULAR_FADE 2, FORCE_PROJECTION 4, ALPHATEST 8, DIFFUSE_LIGHTING 0x10,
// SPECULAR_LIGHTING 0x20; without 0x40 BOX_ENV0/1 masked out); the blend state +0x3E0 (0x4AB7F0).
void Renderer::Impl::setupProjector(GpuMaterial& gm, const LyN::K3D::MaterialLayer& l, LyN::K3D::Assets& assets) {
    auto pm = std::make_shared<ProjectorMaterial>();
    ProjectorMaterial& m = *pm;
    m.p = l.projector;
    namespace F = LyN::K3D::ProjectorFlags;
    const u32 flags = m.p.flags;
    u32& f = m.features;

    if (flags & F::kDistFade) f |= Proj::kDistFade;
    if (flags & F::kAngularFade) f |= Proj::kAngularFade;
    if (flags & F::kForce) f |= Proj::kForce;
    if (flags & F::kAlphaTest) f |= Proj::kAlphaTest;
    if (flags & F::kDiffuseLighting) f |= Proj::kDiffuseLighting;
    if (flags & F::kSpecularLighting) f |= Proj::kSpecularLighting;
    m.diffuse = m.normal = white;
    if (u32 key = l.slotKey(0)) {
        if (id<MTLTexture> t = texture(key, assets)) {
            m.diffuse = t;
            f |= Proj::kDiffuse;
        }
    }

    if (u32 key = l.slotKey(1); key && (flags & (F::kDiffuseLighting | F::kSpecularLighting))) {
        if (auto t = assets.texture(key)) {
            if (id<MTLTexture> tex = texture(key, assets)) {
                m.normal = tex;
                f |= Proj::kBump;
                if (t->data.format == LyN::K3D::PixelFormat::BC5) f |= Proj::kBc5;
            }
        }
    }

    if (m.p.uv.transforms()) f |= Proj::kUvTransform;

    // [I] A planar mapper's projection isn't made here (none of the two shipped layers' is planar)
    // Blend states 0x25..0x28: the forward blend modes 1..4 (alpha, premultiplied, additive, One/One);
    // [I] another state (none shipped) draws as 0x25
    m.blend = m.p.blendState >= 0x25 && m.p.blendState <= 0x28 ? m.p.blendState - 0x24 : 1;
    std::copy(l.slotParams[0].color, l.slotParams[0].color + 4, m.diffuseColor);  // PS c9 (+0x5C)
    gm.projector = pm;
    gm.alpha = LyN::K3D::AlphaMode::Blend;
}

// 0x4FE8D0's constants (VS c17..c32) and the draw setup's (PS c5..c10, the samplers), then the part
// drawn as the forward pass's other run-time items (encodeForward: its depth range and skinning).
void Renderer::Impl::drawProjector(id<MTLRenderCommandEncoder> enc, const DrawItem& d, const Camera& cam,
                                   FrameStats& stats) {
    const ProjectorMaterial& m = *d.material->projector;
    const LyN::K3D::MatAnimProjectorDraw* pd = d.matAnim ? d.matAnim->projector.get() : nullptr;
    if (!pd || pd->count == 0) return;  // (FORCE_PROJECTION: the loader clears it)
    const u32 count = std::min<u32>(pd->count, 4);
    ProjUniforms u{};
    std::copy(d.uniforms.model, d.uniforms.model + 16, u.model);
    worldViewProj(d.uniforms.model, u.modelViewProj);
    for (u32 k = 0; k < count; k++) {
        const LyN::K3D::MatAnimProjectorDraw::Slot& s = pd->slots[k];
        for (int j = 0; j < 3; j++)
            std::copy(s.worldToTexture[j], s.worldToTexture[j] + 4, u.worldToTexture[3 * k + j]);
        std::copy(s.direction, s.direction + 4, u.projDirection[k]);
    }

    f32 rows[8];
    LyN::K3D::uvMatrix(m.p.uv, uvClock, rows);
    std::copy(rows, rows + 8, &u.uvMat[0][0]);

    // c5, c6: per slot (1 / f) × −1 and 1 / f, f its depth-fade fraction clamped to 0.01..1 (an unused
    // slot's, zero, as 0.01); c7: the slots' fades
    for (u32 k = 0; k < 4; k++) {
        const f32 fraction = k < count ? pd->slots[k].distFadeFraction : 0.0f;
        f32 frac = fraction - 0.01f >= 0.0f ? fraction : 0.01f;
        if (1.0f - fraction < 0.0f) frac = 1.0f;
        const f32 inv = 1.0f / frac;
        f32* fade = k < 2 ? u.distFade12 : u.distFade34;
        fade[2 * (k & 1)] = inv * -1.0f;
        fade[2 * (k & 1) + 1] = inv;
        u.globalFade[k] = k < count ? pd->slots[k].fade : 0.0f;
    }

    u.thresholdSelfIllum[0] = m.p.threshold;  // c8: +0x8C, +0x3F4, 0, 0
    u.thresholdSelfIllum[1] = m.p.selfIllum;
    std::copy(m.diffuseColor, m.diffuseColor + 4, u.diffuseColor);
    u.specParam[0] = m.p.specIntensity;  // c10: +0x3E4, +0x3E8, +0x3F0, +0x3EC
    u.specParam[1] = m.p.specPower;
    u.specParam[2] = m.p.envBlur;
    u.specParam[3] = m.p.envIntensity;

    // ps_GlobalLighting.mViewI (0x4CF530, c28..c30): the view's axes in the world, the camera's matrix
    // (0x4B5B40: X, −Z, Y) through the context's +0xE0 / +0x120 (0x482F90)
    const Gear::Vec3 forward = cam.forward(), right = cam.right(), up = Gear::cross(right, forward);
    const Gear::Vec3 axes[3] = {right, up * -1.0f, forward};
    for (int i = 0; i < 3; i++) u.viewI[i][0] = axes[i].x, u.viewI[i][1] = axes[i].y, u.viewI[i][2] = axes[i].z;
    std::copy(d.uniforms.sh, d.uniforms.sh + 16, &u.sh[0][0]);
    for (int i = 0; i < 16; i++) (&u.sh[0][0])[i] *= precompFactor(d);  // 0x5AF630
    u.features[0] = m.features;
    u.features[1] = d.uniforms.params[0] > 0 ? 1 : 0;  // USE_SH
    u.features[2] = count;  // USE_PROJ2..4
    if (m.features & (Proj::kDiffuseLighting | Proj::kSpecularLighting)) {
        // The lit forward pass (pass mask 0x20000000): the draw's forward lights
        const ForwardLights fl = pickForwardLightsFor(d);
        std::copy(fl.index, fl.index + 12, u.lights);
        u.lightCounts[0] = fl.omni;
        u.lightCounts[1] = fl.spot;
    }

    [enc setRenderPipelineState:d.palette ? projForwardSkinned[m.blend] : projForward[m.blend]];
    [enc setDepthStencilState:depthDecal];  // the list's default: LESSEQUAL, no depth writes
    [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];

    // Samplers 0..3 the projections' textures with the manager's +0x141C (clamped, bilinear: the
    // forward pass's sampler 1), or Internal/White; 4 the diffuse, 5 the normal map
    for (u32 k = 0; k < 4; k++) {
        id<MTLTexture> t = nil;
        if (k < count && pd->slots[k].texture) t = texture(pd->slots[k].texture, *assets);
        [enc setFragmentTexture:t ? t : white atIndex:k];
    }

    [enc setFragmentTexture:m.diffuse atIndex:4];
    [enc setFragmentTexture:m.normal atIndex:5];
    if (d.maxZ < 1.0f)
        [enc setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, double(d.maxZ)}];
    if (d.palette) {
        [enc setVertexBuffer:d.mesh->blend offset:0 atIndex:5];  // include/OpGeom.h kSkinBlendBuffer
        [enc setVertexBuffer:d.palette offset:0 atIndex:6];  // kSkinPaletteBuffer
    }

    drawIndexed(enc, d, stats);
    if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, 1}];
}

}  // namespace Host::Render
