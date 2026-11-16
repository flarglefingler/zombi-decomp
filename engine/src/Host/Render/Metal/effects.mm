// Effects: the light shaft mesh, lens flares and the refraction perturbation pass.
#include "Render/Metal/renderer_impl.h"

#include "Gear/Math/Random.h"

namespace Host::Render {

// K3D_ShaftVisual (0x4C6190), spot part, in light space (axis +Y, apex at the origin): 20
// planes through the apex at x = -1..1, 20 at z = -1..1, and 40 squares across the axis at
// y = 0.025..1; 360 vertices, 200 triangles, each with its plane's normal.
// Each slice also gets the modulation texture's coordinates: UV0 a fixed pattern over the
// slice (planes: apex 0.5, 0; middle 0.125 and 0.375, 0.5; far end 0.25 and 0.75, 1; squares:
// 0.5 -+ half their size) shifted by a random walk, and UV1 its scroll direction, cycling
// through (2, 0), (-1, 2), (-1, -2). After each slice the walk moves by (r * 2 - 1) * 0.025 in
// u and v, r two entries of the random table (core::randomTable) at its shared cursor. The
// original builds the mesh once, at the renderer's start (0x484060); that nothing reads the
// table before it, so the cursor is 0, is inferred (the other readers run in game).
void Renderer::Impl::buildShaftMesh() {
    constexpr int kFloats = 10;  // position, normal, UV0, UV1
    std::vector<f32> v;
    std::vector<u32> idx;
    Gear::RandomTable& rnd = Gear::randomTable();
    const f32 dirs[3][2] = {{2, 0}, {-1, 2}, {-1, -2}};
    f32 walkU = 0, walkV = 0;
    u32 dir = 0;

    auto add = [&](f32 x, f32 y, f32 z, f32 u, f32 uvV) {
        v.insert(v.end(), {x, y, z, 0, 0, 0, walkU + u, walkV + uvV, dirs[dir][0], dirs[dir][1]});
    };

    auto nextSlice = [&]() {
        dir = (dir + 1) % 3;
        walkU = (rnd.next() * 2.0f - 1.0f) * 0.025f + walkU;
        walkV = (rnd.next() * 2.0f - 1.0f) * 0.025f + walkV;
    };

    for (int plane = 0; plane < 2; plane++) {
        for (int i = 0; i < 20; i++) {
            const f32 t = f32(i) / 19.0f * 2.0f - 1.0f;
            const u32 b = u32(v.size() / kFloats);
            add(0, 0, 0, 0.5f, 0.0f);
            if (plane == 0) {
                add(t * 0.5f, 0.5f, -0.5f, 0.125f, 0.5f), add(t * 0.5f, 0.5f, 0.5f, 0.375f, 0.5f);
                add(t, 1, -1, 0.25f, 1.0f), add(t, 1, 1, 0.75f, 1.0f);
            } else {
                add(-0.5f, 0.5f, t * 0.5f, 0.125f, 0.5f), add(0.5f, 0.5f, t * 0.5f, 0.375f, 0.5f);
                add(-1, 1, t, 0.25f, 1.0f), add(1, 1, t, 0.75f, 1.0f);
            }

            idx.insert(idx.end(), {b, b + 1, b + 2, b + 1, b + 3, b + 2, b + 2, b + 3, b + 4});
            nextSlice();
        }
    }

    for (int i = 0; i < 40; i++) {
        const f32 a = f32(i + 1) * 0.025f, h = a * 0.5f;
        const u32 b = u32(v.size() / kFloats);
        add(-a, a, -a, 0.5f - h, 0.5f - h), add(a, a, -a, h + 0.5f, 0.5f - h);
        add(-a, a, a, 0.5f - h, h + 0.5f), add(a, a, a, h + 0.5f, h + 0.5f);
        idx.insert(idx.end(), {b, b + 1, b + 2, b + 2, b + 1, b + 3});
        nextSlice();
    }

    for (size_t t = 0; t < idx.size(); t += 3) {  // flat: one normal per slice
        Gear::Vec3 p[3];
        for (int k = 0; k < 3; k++)
            p[k] = {v[idx[t + k] * kFloats], v[idx[t + k] * kFloats + 1], v[idx[t + k] * kFloats + 2]};
        const Gear::Vec3 n = Gear::normalize(Gear::cross(p[1] - p[0], p[2] - p[0]));
        for (int k = 0; k < 3; k++) {
            f32* vn = &v[idx[t + k] * kFloats + 3];
            vn[0] = n.x, vn[1] = n.y, vn[2] = n.z;
        }
    }

    shaftVertices = [device newBufferWithBytes:v.data()
                                        length:v.size() * sizeof(f32)
                                       options:MTLResourceStorageModeShared];
    shaftIndices = [device newBufferWithBytes:idx.data()
                                       length:idx.size() * sizeof(u32)
                                      options:MTLResourceStorageModeShared];
    shaftIndexCount = u32(idx.size());
}

// deviations.md #3: the dirt texture read as stored, blurred and made neutral where it's
// faint, once (cs_restore_lens_dirt); PS_LensFlare_Render stretches it.
id<MTLTexture> Renderer::Impl::restoredDirt(u32 texKey, LyN::K3D::Assets& assets) {
    if (auto it = restoredDirts.find(texKey); it != restoredDirts.end()) return it->second;
    id<MTLTexture> raw = rawTexture(texKey, assets), restored = nil;
    if (raw) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                     width:raw.width
                                                                                    height:raw.height
                                                                                 mipmapped:NO];

        d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        d.storageMode = MTLStorageModePrivate;
        restored = [device newTextureWithDescriptor:d];
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
        ce.label = @"lens dirt restore";
        [ce setComputePipelineState:dirtRestorePass];
        [ce setTexture:raw atIndex:0];
        [ce setTexture:restored atIndex:1];
        [ce setSamplerState:clampSampler atIndex:0];
        [ce dispatchThreads:MTLSizeMake(raw.width, raw.height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
        [ce endEncoding];
        [cb commit];  // the queue runs it before any frame that samples it
    }

    restoredDirts.emplace(texKey, restored);
    return restored;
}

void Renderer::Impl::placeLensFlare(GpuLensFlare& flare, const Gear::Mat4& matrix) {
    // 0x63F550(change 2) -> 0x4C2B90: the visual item's current matrix. The flare's source, the
    // occlusion query's cube (0xC13AC0) and the instance's bounding volume all use it, including
    // for a moving hierarchy child.
    flare.position = matrix.transformPoint({0, 0, 0});
    flare.world = matrix;
    for (int i = 0; i < 8; i++) {
        // 0xC13AC0 draws the view's helper cube (view +0x2F48; 0x4CE130 with side 2 puts its
        // corners at (i - 0.5) * 2 = -1 and 1) with the instance's matrix times the view-projection.
        // The .lns box isn't part of the query.
        const Gear::Vec3 cubeCorner{(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f};
        const Gear::Vec3 cubeWorld = matrix.transformPoint(cubeCorner);
        flare.cube[i][0] = cubeWorld.x;
        flare.cube[i][1] = cubeWorld.y;
        flare.cube[i][2] = cubeWorld.z;
        flare.cube[i][3] = 1;

        // The .lns box is the instance's bounding volume (0x8342A0 writes it into the volume
        // 0x76D5F0 made from -1..1 and gave the instance, 0x4D0760: +0x60), which the view's
        // collection tests under the instance's matrix (0x47D820: volume vt+0x24).
        const Gear::Vec3 boxCorner{(i & 1) ? flare.flare->boxMax[0] : flare.flare->boxMin[0],
                                   (i & 2) ? flare.flare->boxMax[1] : flare.flare->boxMin[1],
                                   (i & 4) ? flare.flare->boxMax[2] : flare.flare->boxMin[2]};
        const Gear::Vec3 boxWorld = matrix.transformPoint(boxCorner);

        if (i == 0) {
            flare.boundsMin = boxWorld;
            flare.boundsMax = boxWorld;
        }

        flare.boundsMin = {std::min(flare.boundsMin.x, boxWorld.x), std::min(flare.boundsMin.y, boxWorld.y),
                           std::min(flare.boundsMin.z, boxWorld.z)};
        flare.boundsMax = {std::max(flare.boundsMax.x, boxWorld.x), std::max(flare.boundsMax.y, boxWorld.y),
                           std::max(flare.boundsMax.z, boxWorld.z)};
    }
}

void Renderer::Impl::setLensFlares(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    flares.clear();
    flareSectors.clear();
    placedFlares.clear();
    for (const LyN::K3D::SceneLensFlare& sf : scene.lensFlares) {
        flareSectors.push_back(sf.sectors);
        placedFlares[sf.objectKey].push_back(flares.size());
        GpuLensFlare g;
        g.flare = sf.flare;
        g.objectKey = sf.objectKey;
        g.lnsKey = sf.lnsKey;
        g.registered = sf.registered;
        g.intensity = sf.flare->intensity;
        g.first = (sf.flare->flags & 0x40) != 0;
        placeLensFlare(g, sf.transform);
        for (const LyN::K3D::LensFlare::Element& e : sf.flare->elements) {
            g.sprites.push_back(e.texture ? texture(e.texture, assets) : nil);
            id<MTLTexture> dirt = nil;
            if (e.dirt) dirt = options.restoreLensDirt ? restoredDirt(e.dirt, assets) : texture(e.dirt, assets);
            g.dirts.push_back(dirt);
        }

        flares.push_back(std::move(g));
    }

    flareVisibility = [device newBufferWithLength:std::max<size_t>(flares.size(), 1) * sizeof(f32)
                                          options:MTLResourceStorageModeShared];
    flareHits = [device newBufferWithLength:std::max<size_t>(flares.size(), 1) * sizeof(u32)
                                    options:MTLResourceStorageModePrivate];
    flareSeen.assign(flares.size(), 0);
    LOG_INFO("renderer: %zu lens flares", flares.size());
}

// The flares' occlusion queries (0xC13AC0, tech_LensFlare_OcclQuery), issued where the original
// issues them: at the end of the G-buffer pass ("Z Color buffer", 0x4CA3C0, after its list), so
// against the opaque scene's depth before any forward draw. Each collected flare's helper cube is
// drawn with the depth test and no writes (depth state (1, 0)), at the full depth range (0xC13AC0
// resets the viewport's when the last draw narrowed it); any pixel passing makes the flare
// visible. The flares' pass reads the results later in the frame (0xC13C60 -> 0x5A96B0).
void Renderer::Impl::encodeLensFlareQueries(id<MTLCommandBuffer> cb, const FrameUniforms& fu) {
    if (flares.empty()) return;

    // A flare is an item of its object's sectors while its render instance is registered (0x63F550):
    // one the view doesn't collect isn't queried, eased or drawn, and keeps its visibility (+0x84)
    // until it's collected again. The collection tests the instance's bounding volume (0x47D820 ->
    // the box volume's vt+0x24, 0xB70D30): the .lns box under the instance's matrix, oriented.
    flareSeen.assign(flares.size(), 0);
    bool any = false;
    for (size_t fi = 0; fi < flares.size() && fi < flareSectors.size(); fi++) {
        const GpuLensFlare& g = flares[fi];
        bool seen = false;
        if (g.registered && g.flare && viewSees(g.flare->viewports)) {
            const Gear::Vec3 boxMin{g.flare->boxMin[0], g.flare->boxMin[1], g.flare->boxMin[2]};
            const Gear::Vec3 boxMax{g.flare->boxMax[0], g.flare->boxMax[1], g.flare->boxMax[2]};
            seen = sectorView.acceptsOrientedBox(flareSectors[fi], g.world, boxMin, boxMax);
        }

        flareSeen[fi] = seen;
        if (debug.logFlareVolumes && g.registered && g.flare && viewSees(g.flare->viewports)) {  // ZD_LOG_FLARE_VOLUMES
            const bool box = sectorView.acceptsBox(flareSectors[fi], g.boundsMin, g.boundsMax);
            if (box != seen)
                LOG_INFO("flare %zu (%s, light at %.2f %.2f %.2f): the oriented volume %s it, the world box %s", fi,
                         library ? library->nameOf(g.objectKey).c_str() : "?", g.position.x, g.position.y, g.position.z,
                         seen ? "keeps" : "drops", box ? "keeps" : "drops");
        }

        any |= flareSeen[fi] != 0;
    }

    id<MTLBlitCommandEncoder> be = beginBlit(cb, "lens flare query reset");
    [be fillBuffer:flareHits range:NSMakeRange(0, flareHits.length) value:0];
    [be endEncoding];
    if (!any) return;

    MTLRenderPassDescriptor* qp = [MTLRenderPassDescriptor renderPassDescriptor];
    qp.depthAttachment.texture = depthRT;
    qp.depthAttachment.loadAction = MTLLoadActionLoad;
    qp.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> qe = beginPass(cb, qp, "lens flare queries");
    [qe setRenderPipelineState:flareQueryPass];
    [qe setDepthStencilState:depthDecal];  // less-equal, no depth writes
    [qe setCullMode:MTLCullModeNone];  // 0xC13AC0: D3DRS_CULLMODE = D3DCULL_NONE
    [qe setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [qe setFragmentBuffer:flareHits offset:0 atIndex:3];
    for (size_t fi = 0; fi < flares.size(); fi++) {
        if (!flareSeen[fi]) continue;
        FlareQueryUniforms q{};
        std::copy(&flares[fi].cube[0][0], &flares[fi].cube[0][0] + 32, &q.box[0][0]);
        q.flare = u32(fi);
        [qe setVertexBytes:&q length:sizeof(q) atIndex:2];
        [qe setFragmentBytes:&q length:sizeof(q) atIndex:2];
        [qe drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:36];
    }

    [qe endEncoding];
}

// 0xC13C60 for every flare the view collected (encodeLensFlareQueries), into the half-size lens
// flare buffer. Returns false when nothing was drawn.
bool Renderer::Impl::encodeLensFlares(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Gear::Mat4& vp,
                                      const Camera& cam, u32 w, u32 h) {
    if (flares.empty() || flareSeen.size() != flares.size()) return false;
    const f32 screenAspect = f32(w) / f32(std::max(h, 1u));
    const f32 tanHalfFov = std::tan(cam.fovY * 0.5f);
    const Gear::Vec3 forward = cam.forward();
    const std::vector<u8>& seen = flareSeen;

    // Each flare's visibility: the query result times the distance fades, eased over
    // frames by the smoothing factor (0xC13C60), or taken at once the first time a flare with
    // flag 0x40 is drawn. It stays on the GPU.
    id<MTLComputeCommandEncoder> ce = beginCompute(cb, "lens flare visibility");
    [ce setComputePipelineState:flareVisibilityPass];
    [ce setBuffer:flareVisibility offset:0 atIndex:3];
    [ce setBuffer:flareHits offset:0 atIndex:4];
    for (size_t fi = 0; fi < flares.size(); fi++) {
        if (!seen[fi]) continue;
        const LyN::K3D::LensFlare& f = *flares[fi].flare;
        const f32 camDist = Gear::length(cam.position - flares[fi].position);
        f32 fade = 1;

        if (f.flags & 2) fade = std::clamp((camDist - f.fadeIn[0]) / (f.fadeIn[1] - f.fadeIn[0]), 0.0f, 1.0f);
        if (f.flags & 4) fade *= 1 - std::clamp((camDist - f.fadeOut[0]) / (f.fadeOut[1] - f.fadeOut[0]), 0.0f, 1.0f);
        FlareVisibilityUniforms v{};
        v.fade = fade;
        v.smoothing = f.smoothing;
        v.intensity = flares[fi].intensity;
        v.first = flares[fi].first ? 1 : 0;
        flares[fi].first = false;
        v.flare = u32(fi);
        [ce setBytes:&v length:sizeof(v) atIndex:2];
        [ce dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    }

    [ce endEncoding];

    MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
    d.colorAttachments[0].texture = lensRT;
    d.colorAttachments[0].loadAction = MTLLoadActionClear;
    d.colorAttachments[0].storeAction = MTLStoreActionStore;
    d.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    id<MTLRenderCommandEncoder> e = beginPass(cb, d, "lens flares");

    // (every set of the pass's pipeline, vertex slot 3, sampler 0 and textures goes through the encoder's
    // state cache: a flare's sprite or dirt texture that the last element bound isn't bound again)
    EncoderState& state = EncoderState::of(e);
    state.pipeline(flarePass);
    state.vertexBuffer(flareVisibility, 0, 3);  // the flares' visibility, which the vertex shader reads
    state.fragmentSampler(clampSampler, 0);
    int drawn = 0;
    for (size_t fi = 0; fi < flares.size(); fi++) {
        if (!seen[fi]) continue;
        const GpuLensFlare& g = flares[fi];
        const LyN::K3D::LensFlare& f = *g.flare;
        const Gear::Vec3 p = g.position;
        const f32 clip[4] = {vp.at(0, 0) * p.x + vp.at(0, 1) * p.y + vp.at(0, 2) * p.z + vp.at(0, 3),
                             vp.at(1, 0) * p.x + vp.at(1, 1) * p.y + vp.at(1, 2) * p.z + vp.at(1, 3), 0,
                             vp.at(3, 0) * p.x + vp.at(3, 1) * p.y + vp.at(3, 2) * p.z + vp.at(3, 3)};

        if (clip[3] <= 1e-4f) continue;
        const f32 lx = clip[0] / clip[3] * 0.5f + 0.5f, ly = clip[1] / clip[3] * 0.5f + 0.5f;
        const f32 cx = 0.5f - lx, cy = 0.5f - ly;
        const f32 dist = std::sqrt(cx * cx + cy * cy);  // from the screen centre
        const bool inFront = Gear::dot(p - cam.position, forward) > 0;

        for (size_t i = 0; i < f.elements.size(); i++) {
            const LyN::K3D::LensFlare::Element& el = f.elements[i];
            if (!g.sprites[i]) continue;
            auto lerpBy = [&](const f32 v[2], u32 flag) {
                return (el.flags & flag) ? (1 - dist) * v[0] + v[1] * dist : v[0];
            };

            f32 size = lerpBy(el.size, 2);
            const f32 alpha = lerpBy(el.alpha, 8);
            const f32 aspect = lerpBy(el.aspect, 4);
            const f32 ex = el.position * cx + 0.5f, ey = el.position * cy + 0.5f;

            if (el.flags & 0x20) size /= clip[3] * tanHalfFov;
            f32 angle = el.rotation * 0.017453292f;
            bool flip = false;
            if (el.flags & 1) {  // turned to face the light
                const f32 dx = 0.5f - ex, dy = 0.5f - ey;
                const f32 r = std::sqrt(dx * dx + dy * dy);
                f32 a = r > 0 ? std::acos(std::clamp(std::fabs(dx) / r, 0.0f, 1.0f)) : 0.0f;

                if (ex < 0.5f) a = -a, flip = true;
                if (ey < 0.5f) a = -a;
                angle += a;
            }

            const f32 edge = inFront ? std::clamp(el.edgeFade * (1 - dist * 1.4142135f), 0.0f, 1.0f) : 0.0f;

            // The original skips elements whose alpha (with the visibility) is under 1/255;
            // the visibility is applied on the GPU here.
            const f32 a = alpha * edge;
            if (a < 1.0f / 255.0f) continue;
            FlareElementUniforms u{};
            u.centerHalf[0] = ex, u.centerHalf[1] = ey;
            u.centerHalf[2] = size * aspect * 0.5f, u.centerHalf[3] = size * 0.5f;
            u.rotation[0] = std::cos(angle), u.rotation[1] = std::sin(angle), u.rotation[2] = flip ? 1.0f : 0.0f;
            u.rotation[3] = screenAspect;

            // 0.25 because the lens buffer is merged in packed RGB10A2 units like the bloom
            const f32 k = el.intensity * 0.25f / 255.0f;
            u.color[0] = f32(el.color & 0xFF) * k;
            u.color[1] = f32((el.color >> 8) & 0xFF) * k;
            u.color[2] = f32((el.color >> 16) & 0xFF) * k;
            u.color[3] = a;
            if (g.dirts[i]) {
                u.dirt[0] = 1;
                u.dirt[1] = options.restoreLensDirt ? 1.0f : 0.0f;
                u.dirt[2] = kLensDirtRestore * options.lensDirtStrength;
            }

            u.flare = u32(fi);
            [e setVertexBytes:&u length:sizeof(u) atIndex:2];
            [e setFragmentBytes:&u length:sizeof(u) atIndex:2];
            state.fragmentTexture(g.sprites[i], 1);
            state.fragmentTexture(g.dirts[i] ? g.dirts[i] : white, 2);
            [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
            drawn++;
        }
    }

    [e endEncoding];
    return drawn > 0;
}

// Refraction (slot 3). Its test (0x51F110) passes when the view's refraction list (view80+0x1244,
// pass bit 0x10: the visible draws with a K3D_material_Refraction layer) isn't empty. Its draw
// (0x51EEB0) clears RefractionPerturbationTex (A8R8G8B8, the view's size) to (127, 127, 0, 0),
// the colour 0x00007F7F with bytes swapped to D3D's order (0xB605F0), and draws the list into it
// over the scene's depth (view+0xA5AC) with the list renderer view+0x2F08 (ctor 0x4C9A90, pass
// mask 0x10, begin 0x4C9B60): blend state 0, no alpha test, depth LESSEQUAL with writes (DS
// (4,0), view+0x163C, for draws with the .vii z-test bit), each part culled as usual
// (0x5A8540). The list isn't sorted (0x4A9C40 sorts other lists). Settings flag 8 (half size,
// without the depth buffer, read bilinear) isn't done: no shipped settings use it. Returns
// whether the list had anything.
bool Renderer::Impl::encodeRefraction(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Frustum& frustum,
                                      const std::vector<DrawItem>& meshItems,
                                      const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                                      FrameStats& stats) {
    std::vector<const DrawItem*> items;
    const std::vector<DrawItem>* lists[2] = {&refractionItems, &meshItems};
    for (const std::vector<DrawItem>* list : lists)
        for (const DrawItem& d : *list)
            if (visible(frustum, d)) items.push_back(&d);
    const bool particles = !particleDraws.empty() && !debug.noParticles;
    if (items.empty() && !particles) return false;

    // The post chain reads the G-buffer's depth (GBufferZRead), which these writes don't reach
    if (postDepth == depthRT) {
        id<MTLBlitCommandEncoder> be = beginBlit(cb, "refraction: opaque depth copy");
        [be copyFromTexture:depthRT toTexture:sceneDepthRT];
        [be endEncoding];
        postDepth = sceneDepthRT;
    }

    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = perturbationRT;
    rp.colorAttachments[0].loadAction = MTLLoadActionClear;
    rp.colorAttachments[0].clearColor = MTLClearColorMake(127.0 / 255.0, 127.0 / 255.0, 0, 0);
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    rp.depthAttachment.texture = depthRT;
    rp.depthAttachment.loadAction = MTLLoadActionLoad;
    rp.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, rp, "refraction perturbation");
    [enc setDepthStencilState:depthLessEqualWrite];
    [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentSamplerState:sampler atIndex:0];

    // VS_UVConst (0x4D4020, the UV clock), VS_RefElement (0x4F4FD0, once a frame), PS_RefElement
    auto bind = [&](const RefractionMaterial& m, const f32 model[16], bool vertexColours) {
        RefractionUniforms u{};
        std::copy(model, model + 16, u.model);
        worldViewProj(model, u.modelViewProj);
        for (int k = 0; k < 2; k++) {
            f32 rows[8];
            LyN::K3D::uvMatrix(m.uv[k], uvClock, rows);
            std::copy(rows, rows + 4, u.uvMat[2 * k]);
            std::copy(rows + 4, rows + 8, u.uvMat[2 * k + 1]);
        }

        if (m.features & Refr::kAnimatedTexture) {
            u.atlas[0] = m.columns;
            u.atlas[1] = 1.0f / m.columns;
            u.atlas[3] = m.speed * globalTime;
        }

        u.bumpParams[0] = m.intensity;
        u.features[0] = m.features;
        u.features[1] = vertexColours ? 1 : 0;  // USE_RLI1
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentTexture:m.bump atIndex:0];
        [enc setFragmentTexture:m.mask atIndex:1];
    };

    if (!items.empty()) {
        [enc setRenderPipelineState:refractionPass];
        for (const DrawItem* d : items) {
            bind(*d->material->refraction, d->uniforms.model, (d->uniforms.features2[0] & 1) != 0);
            drawIndexed(enc, *d, stats);
        }
    }

    if (particles) {  // world-space quads with vertex colours
        [enc setRenderPipelineState:refractionParticlePass];
        const Gear::Mat4 identity = Gear::Mat4::identity();
        for (const ParticleDraw& p : particleDraws) {
            bind(*p.material->refraction, identity.m, true);
            drawParticles(enc, p, particleVertices, stats);
        }
    }

    [enc endEncoding];
    return true;
}

}  // namespace Host::Render
