// Debug output: ZD_PICK and ZD_ENV_DUMP.
#include "render/metal/renderer_impl.h"

namespace render {

void Renderer::Impl::pick(const Camera& cam, u32 w, u32 h, u32 x, u32 y, const std::vector<DrawItem>& extra) {
    if (!pickPipeline) {
        NSError* error = nil;
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = fn("rabbids/basic", "GM_vs_Main");
        pd.fragmentFunction = fn("editor/picking_Rendering", "PS_Picking");
        pd.vertexDescriptor = gbufferVertexDescriptor;
        pd.depthAttachmentPixelFormat = kDepthFormatMtl();
        pickPipeline = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!pickPipeline) {
            LOG_ERROR("pick pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }
    std::vector<std::pair<const DrawItem*, const char*>> all;
    auto add = [&](const std::vector<DrawItem>& list, const char* pass) {
        for (const DrawItem& d : list)
            if (lodShown(d) && sectorVisible(d)) all.push_back({&d, pass});
    };
    add(opaque, "opaque");
    add(mask, "alpha test");
    add(sfxOpaque, "SplashRabbids G-buffer");
    add(decals, "decal");
    add(skies, "sky");
    add(smogItems, "smog volume");
    add(blend, "forward");
    add(refractionItems, "refraction (perturbation texture)");
    add(extra, "mesh particle");
    id<MTLBuffer> hits = [device newBufferWithLength:std::max<size_t>(all.size(), 1) * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
    std::memset(hits.contents, 0, hits.length);
    FrameUniforms fu{};
    const core::Mat4 proj = core::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
    copyMatrix(proj * cam.view(), fu.viewProj);
    setPassViewProj(proj, cam.view());
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.depthAttachment.texture = depthRT;
    p.depthAttachment.loadAction = MTLLoadActionLoad;
    p.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:p];
    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionLessEqual;  // the surface that wrote the depth passes too
    dd.depthWriteEnabled = NO;
    [enc setRenderPipelineState:pickPipeline];
    [enc setDepthStencilState:[device newDepthStencilStateWithDescriptor:dd]];
    [enc setCullMode:MTLCullModeNone];
    [enc setScissorRect:MTLScissorRect{x, y, 1, 1}];
    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentBuffer:hits offset:0 atIndex:3];
    FrameStats unused;
    for (u32 i = 0; i < all.size(); i++) {
        const DrawItem& d = *all[i].first;
        DrawUniforms du = d.uniforms;
        worldViewProj(du.model, du.modelViewProj);
        [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
        const u32 id = i * 2;  // bit 0: passes the depth test
        [enc setFragmentBytes:&id length:sizeof(id) atIndex:4];
        drawIndexed(enc, d, unused);
    }
    // The transparent draws again without the depth test: SplashRabbids vertex shaders can move
    // vertices (noise), so their depth may not match the plain transform
    dd.depthCompareFunction = MTLCompareFunctionAlways;
    [enc setDepthStencilState:[device newDepthStencilStateWithDescriptor:dd]];
    for (u32 i = 0; i < all.size(); i++) {
        const DrawItem& d = *all[i].first;
        if (d.material->alpha != k3d::AlphaMode::Blend && !d.material->sfx && !d.material->smog) continue;
        DrawUniforms du = d.uniforms;
        worldViewProj(du.model, du.modelViewProj);
        [enc setVertexBytes:&du length:sizeof(DrawUniforms) atIndex:2];
        const u32 id = i * 2 + 1;
        [enc setFragmentBytes:&id length:sizeof(id) atIndex:4];
        drawIndexed(enc, d, unused);
    }
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    const u32* hit = static_cast<const u32*>(hits.contents);
    LOG_INFO("pick %u,%u:", x, y);
    // Particle quads covering the pixel (on the CPU, without the depth test)
    if (particleWorld) {
        std::vector<vfx::ParticleVertex> quads;
        std::vector<vfx::ParticleBatch> batches;
        const core::Vec3 forward = cam.forward(), right = cam.right();
        particleWorld->build(cam.position, right, core::cross(right, forward), forward, quads, batches);
        const core::Mat4 vp = proj * cam.view();
        const f32 px = (f32(x) + 0.5f) / f32(w) * 2 - 1, py = 1 - (f32(y) + 0.5f) / f32(h) * 2;
        auto toScreen = [&](const vfx::ParticleVertex& v, f32& sx, f32& sy) {
            const f32 X = v.position[0], Y = v.position[1], Z = v.position[2];
            const f32 cx = vp.at(0, 0) * X + vp.at(0, 1) * Y + vp.at(0, 2) * Z + vp.at(0, 3);
            const f32 cy = vp.at(1, 0) * X + vp.at(1, 1) * Y + vp.at(1, 2) * Z + vp.at(1, 3);
            const f32 cw = vp.at(3, 0) * X + vp.at(3, 1) * Y + vp.at(3, 2) * Z + vp.at(3, 3);
            if (cw <= 1e-4f) return false;
            sx = cx / cw, sy = cy / cw;
            return true;
        };
        auto inTri = [&](const f32* a, const f32* b, const f32* c) {
            auto e = [&](const f32* p0, const f32* p1) { return (p1[0] - p0[0]) * (py - p0[1]) - (p1[1] - p0[1]) * (px - p0[0]); };
            const f32 d0 = e(a, b), d1 = e(b, c), d2 = e(c, a);
            return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
        };
        for (const vfx::ParticleBatch& b : batches) {
            u32 covering = 0;
            for (u32 q = 0; q + 3 < b.vertexCount; q += 4) {
                f32 c[4][2];
                bool ok = true;
                for (int k = 0; k < 4; k++) ok = ok && toScreen(quads[b.firstVertex + q + k], c[k][0], c[k][1]);
                if (ok && (inTri(c[0], c[1], c[2]) || inTri(c[0], c[2], c[3]))) covering++;
            }
            if (covering && library)
                LOG_INFO("  particles              %-40s %-36s %u quads, orientation %u, zList %u", library->nameOf(b.system->objectKey).c_str(),
                         library->nameOf(b.emitter->element.pamKey).c_str(), covering, b.emitter->def->orientation, b.system->zList);
        }
    }
    for (u32 i = 0; i < all.size(); i++) {
        if (!hit[i]) continue;
        const DrawItem& d = *all[i].first;
        const GpuMaterial& m = *d.material;
        std::string what = m.sfx ? core::format("SplashRabbids blend %u", m.sfx->p.blendMode)
                                 : core::format("alpha %d blend %u flags %03X", int(m.alpha), m.blendMode, m.forwardFlags);
        what += d.uniforms.lmScale[3] > 0 ? core::format(", lightmap x%.2f %.2f %.2f + %.2f %.2f %.2f", d.uniforms.lmScale[0],
                                                        d.uniforms.lmScale[1], d.uniforms.lmScale[2], d.uniforms.lmOffset[0],
                                                        d.uniforms.lmOffset[1], d.uniforms.lmOffset[2])
              : d.uniforms.params[0] > 0 ? core::format(", SH %.2f %.2f %.2f", d.uniforms.sh[0], d.uniforms.sh[1], d.uniforms.sh[2])
                                         : std::string(", ambient only");
        if (d.cull) what += d.cull == 1 ? ", back faces culled" : ", back faces culled (mirrored)";
        if (d.spotShadow) what += d.spotShadow == 1 ? ", spot shadows: depth batch" : ", spot shadows: material";
        LOG_INFO("  %-22s %-40s %-36s layer %d, zList %u, %s, centre %.1f %.1f %.1f r %.1f%s", all[i].second,
                 library ? library->nameOf(d.objectKey).c_str() : "", library ? library->nameOf(d.mtaKey).c_str() : "",
                 d.layer, d.zList, what.c_str(), d.center.x, d.center.y, d.center.z, d.radius,
                 (hit[i] & 1) ? "" : " (behind the depth, or moved by its vertex shader)");
    }
}

// ZD_ENV_DUMP=prefix (debug): each environment light's captured cube as rows of the faces
// +X -X +Y -Y +Z -Z, one row per level (enlarged), to <prefix><light index>.png.
void Renderer::Impl::dumpEnvCaptures(const std::string& prefix) {
    const u32 s = kEnvCaptureSize;
    for (const EnvLight& e : envLights) {
        if (e.baked || e.pool < 0 || envPool[e.pool].serial != e.serial) continue;
        std::vector<u8> image(size_t(s) * 6 * s * 5 * 4);
        for (u32 m = 0; m < 5; m++) {
            const u32 n = s >> m;
            id<MTLBuffer> buf = [device newBufferWithLength:size_t(n) * n * 4 * 6 options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            for (u32 f = 0; f < 6; f++) {
                [blit copyFromTexture:envPool[e.pool].texture sourceSlice:f sourceLevel:m sourceOrigin:MTLOriginMake(0, 0, 0)
                           sourceSize:MTLSizeMake(n, n, 1) toBuffer:buf destinationOffset:size_t(f) * n * n * 4
                  destinationBytesPerRow:n * 4 destinationBytesPerImage:size_t(n) * n * 4];
            }
            [blit endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            const u8* src = static_cast<const u8*>(buf.contents);
            for (u32 f = 0; f < 6; f++)
                for (u32 y = 0; y < s; y++)
                    for (u32 x = 0; x < s; x++)
                        std::memcpy(&image[((size_t(m) * s + y) * s * 6 + f * s + x) * 4],
                                    src + (size_t(f) * n * n + size_t(y >> m) * n + (x >> m)) * 4, 4);
        }
        const std::string path = prefix + std::to_string(e.light) + ".png";
        if (writePng(path, image.data(), s * 6, s * 5, true)) LOG_INFO("renderer: %s's capture in %s", e.name.c_str(), path.c_str());
    }
}

}  // namespace render
