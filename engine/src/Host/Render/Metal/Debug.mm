// Debug output: ZD_PICK, ZD_SHOW_COLLISION, ZD_SHOW_NAVMESH, ZD_ENV_DUMP, ZD_SHADOW_DUMP and ZD_SHADOW_HASH.
#include "Render/Metal/renderer_impl.h"

#include "CollisionObject/COB.h"
#include "Pilot/NavMeshManager.h"
#include "Render/DebugCollision.h"

#include <cstdio>
#include <mutex>

namespace Host::Render {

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
    add(ldrBloomItems, "LDR bloom (the bloom batch buffer)");
    add(postProcessMaskItems, "post-process mask (the mask texture)");
    add(extra, "mesh particle");
    id<MTLBuffer> hits = [device newBufferWithLength:std::max<size_t>(all.size(), 1) * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
    std::memset(hits.contents, 0, hits.length);
    FrameUniforms fu{};
    const Gear::Mat4 proj = Gear::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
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
        if (d.material->alpha != LyN::K3D::AlphaMode::Blend && !d.material->sfx && !d.material->smog) continue;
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
        std::vector<LyN::Particles::ParticleVertex> quads;
        std::vector<LyN::Particles::ParticleBatch> batches;
        const Gear::Vec3 forward = cam.forward(), right = cam.right();

        particleWorld->build(cam.position, right, Gear::cross(right, forward), forward, quads, batches);
        const Gear::Mat4 vp = proj * cam.view();
        const f32 px = (f32(x) + 0.5f) / f32(w) * 2 - 1, py = 1 - (f32(y) + 0.5f) / f32(h) * 2;
        auto toScreen = [&](const LyN::Particles::ParticleVertex& v, f32& sx, f32& sy) {
            const f32 X = v.position[0], Y = v.position[1], Z = v.position[2];
            const f32 cx = vp.at(0, 0) * X + vp.at(0, 1) * Y + vp.at(0, 2) * Z + vp.at(0, 3);
            const f32 cy = vp.at(1, 0) * X + vp.at(1, 1) * Y + vp.at(1, 2) * Z + vp.at(1, 3);
            const f32 cw = vp.at(3, 0) * X + vp.at(3, 1) * Y + vp.at(3, 2) * Z + vp.at(3, 3);

            if (cw <= 1e-4f) return false;
            sx = cx / cw, sy = cy / cw;
            return true;
        };

        auto inTri = [&](const f32* a, const f32* b, const f32* c) {
            auto e = [&](const f32* p0, const f32* p1) {
                return (p1[0] - p0[0]) * (py - p0[1]) - (p1[1] - p0[1]) * (px - p0[0]);
            };

            const f32 d0 = e(a, b), d1 = e(b, c), d2 = e(c, a);
            return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
        };

        for (const LyN::Particles::ParticleBatch& b : batches) {
            u32 covering = 0;
            for (u32 q = 0; q + 3 < b.vertexCount; q += 4) {
                f32 c[4][2];
                bool ok = true;
                for (int k = 0; k < 4; k++) ok = ok && toScreen(quads[b.firstVertex + q + k], c[k][0], c[k][1]);
                if (ok && (inTri(c[0], c[1], c[2]) || inTri(c[0], c[2], c[3]))) covering++;
            }

            if (covering && library)
                LOG_INFO("  particles              %-40s %-36s %u quads, orientation %u, zList %u",
                         library->nameOf(b.system->objectKey).c_str(),
                         library->nameOf(b.emitter->element.pamKey).c_str(), covering, b.emitter->def->orientation,
                         b.system->zList);
        }
    }

    for (u32 i = 0; i < all.size(); i++) {
        if (!hit[i]) continue;
        const DrawItem& d = *all[i].first;
        const GpuMaterial& m = *d.material;
        std::string what =
            m.sfx ? Gear::format("SplashRabbids blend %u", m.sfx->p.blendMode)
                  : Gear::format("alpha %d blend %u flags %03X", int(m.alpha), m.blendMode, m.forwardFlags);

        what += d.uniforms.lmScale[3] > 0
                    ? Gear::format(", %s x%.2f %.2f %.2f + %.2f %.2f %.2f",
                                   d.uniforms.lmScale[3] > 1.5f ? "RNM lightmaps" : "lightmap", d.uniforms.lmScale[0],
                                   d.uniforms.lmScale[1], d.uniforms.lmScale[2], d.uniforms.lmOffset[0],
                                   d.uniforms.lmOffset[1], d.uniforms.lmOffset[2])
                : d.uniforms.params[0] > 0
                    ? Gear::format(", SH %.2f %.2f %.2f", d.uniforms.sh[0], d.uniforms.sh[1], d.uniforms.sh[2])
                    : std::string(", ambient only");

        // its precomputed-light group and the factor this frame scales it by (0x529FF0, 0x5AF630)
        if (d.uniforms.lmScale[3] > 0 || d.uniforms.params[0] > 0)
            what += Gear::format(" (precomputed group %u x%.2f)", unsigned(d.precompGroup), precompFactor(d));
        if (d.cull) what += d.cull == 1 ? ", back faces culled" : ", back faces culled (mirrored)";
        if (d.spotShadow) what += d.spotShadow == 1 ? ", spot shadows: depth batch" : ", spot shadows: material";
        LOG_INFO("  %-22s %-40s %-36s layer %d, zList %u, %s, centre %.1f %.1f %.1f r %.1f%s", all[i].second,
                 library ? library->nameOf(d.objectKey).c_str() : "", library ? library->nameOf(d.mtaKey).c_str() : "",
                 d.layer, d.zList, what.c_str(), d.center.x, d.center.y, d.center.z, d.radius,
                 (hit[i] & 1) ? "" : " (behind the depth, or moved by its vertex shader)");
    }
}

// ZD_SHOW_COLLISION: the collision objects (cob::World) as the DYN sees them, over the finished
// frame: each face tinted green where it's ground for the player (|up · n| ≥ cos 47°, a ceiling
// too), orange where it's a wall, blue on a COB the player crosses (crossable 0x2), grey on an
// inactive object; a translucent fill and a wireframe. 1 tests the scene's depth, 2 draws through
// everything (debug.collision). COB geometry is cached; its placement and the MOTION shapes
// are read each enabled frame.
void Renderer::Impl::setCollision(const LyN::CollisionObject::World* world) {
    collisionWorld = world;
    collisionMeshes.clear();
    collisionBuilt = false;
}

bool Renderer::Impl::ensureCollision() {
    dynamicCollisionMesh.count = 0;
    if (dynamicCollisionWorld) {
        const auto vertices = dynamicCollisionVertices(*dynamicCollisionWorld);
        if (!vertices.empty()) {
            // A fresh buffer per submitted frame: the GPU may still be reading the previous one.
            dynamicCollisionMesh.vertices = [device newBufferWithBytes:vertices.data()
                                                                length:vertices.size() * sizeof(CollisionVertex)
                                                               options:MTLResourceStorageModeShared];
            dynamicCollisionMesh.count = u32(vertices.size());
            copyMatrix(Gear::Mat4::identity(), dynamicCollisionMesh.model);
        }
    }

    auto ready = [&] { return (!collisionMeshes.empty() || dynamicCollisionMesh.count) && makeCollisionPipeline(); };
    if (collisionBuilt) return ready();
    collisionBuilt = true;
    const LyN::CollisionObject::World* world = collisionWorld;
    if (!world) return ready();
    struct Vertex {
        f32 position[3];
        u8 color[4];
    };

    static_assert(sizeof(Vertex) == 16, "matches CollisionVertex in zd/debug/collision.metal");
    const f32 wallCos = std::cos(47.0f * 3.14159265f / 180.0f);  // the player's (Puppet_HM_First($38D)_1.reflx)
    size_t triangles = 0;
    for (const LyN::CollisionObject::Instance& inst : world->instances) {
        const LyN::CollisionObject::Geometry& g = *inst.geometry;
        std::vector<Vertex> vertices;
        vertices.reserve(size_t(g.triangleCount) * 3);
        for (u32 e = 0; e < g.elements.size(); e++) {
            const LyN::CollisionObject::Geometry::Element& el = g.elements[e];
            for (u32 t = 0; t < el.triangles.size(); t++) {
                const auto& tri = el.triangles[t];
                const Gear::Vec3 a = g.points[tri[0]], b = g.points[tri[1]], c = g.points[tri[2]];
                const Gear::Vec3 local = t < el.normals.size() ? el.normals[t] : Gear::cross(b - a, c - a);
                const Gear::Vec3 n = Gear::normalize(LyN::Math::mulVector(inst.matrix, local));
                u8 rgb[3] = {255, 150, 40};  // wall

                if (!inst.active) {
                    rgb[0] = rgb[1] = rgb[2] = 128;
                } else if (inst.cob.crossable) {
                    rgb[0] = 80, rgb[1] = 140, rgb[2] = 255;
                } else if (std::fabs(n.z) >= wallCos) {
                    rgb[0] = 60, rgb[1] = 220, rgb[2] = 90;  // ground
                }

                for (const Gear::Vec3& p : {a, b, c})
                    vertices.push_back({{p.x, p.y, p.z}, {rgb[0], rgb[1], rgb[2], 255}});
            }
        }

        if (vertices.empty()) continue;
        CollisionMesh m;
        m.instanceIndex = &inst - world->instances.data();
        m.vertices = [device newBufferWithBytes:vertices.data()
                                         length:vertices.size() * sizeof(Vertex)
                                        options:MTLResourceStorageModeShared];
        m.count = u32(vertices.size());
        copyMatrix(inst.matrix.toMat4(), m.model);
        collisionMeshes.push_back(m);
        triangles += vertices.size() / 3;
    }

    if (!makeCollisionPipeline()) {
        collisionMeshes.clear();
        return false;
    }

    LOG_INFO("renderer: ZD_SHOW_COLLISION=%u, %zu collision objects, %zu triangles, %u dynamic triangles",
             debug.collision, collisionMeshes.size(), triangles, dynamicCollisionMesh.count / 3);
    return ready();
}

// The overlays' pipeline (zd/debug/collision.metal): a tinted fill or a wireframe, blended over
// the frame, with or without the scene's depth.
bool Renderer::Impl::makeCollisionPipeline() {
    if (collisionPipeline) return true;
    NSError* error = nil;
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = fn("zd/debug/collision", "vs_Collision");
    pd.fragmentFunction = fn("zd/debug/collision", "ps_Collision");
    pd.colorAttachments[0].pixelFormat = MTLPixelFormat(kColorFormat);
    pd.colorAttachments[0].blendingEnabled = YES;
    pd.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pd.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pd.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
    pd.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    pd.depthAttachmentPixelFormat = kDepthFormatMtl();
    collisionPipeline = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!collisionPipeline) {
        LOG_ERROR("collision pipeline: %s", error.localizedDescription.UTF8String);
        return false;
    }

    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionLessEqual;
    dd.depthWriteEnabled = NO;
    collisionDepthTest = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthCompareFunction = MTLCompareFunctionAlways;
    collisionDepthAlways = [device newDepthStencilStateWithDescriptor:dd];

    return true;
}

// ZD_SHOW_NAVMESH=<layer>: the registered navmeshes of that layer (pilot::NavMeshManager) over the
// finished frame, a translucent fill and a wireframe: teal, a little lighter or darker from one
// triangle to the next; orange where the mask byte isn't 1, purple where the area type isn't 0, grey
// where the triangle is impassable. The path in red, a ribbon with a 0.6 m post at each point,
// drawn over everything.
// ZD_NAVMESH_DEPTH=0 draws through everything; by default the scene's depth hides what's behind it
// (debug.navMesh, navLayer, navDepthTest). Built the first frame it's drawn, and again for another
// layer or path.
void Renderer::Impl::setNavMesh(const LyN::Pilot::NavMeshManager* meshes, const std::vector<Gear::Vec3>& path) {
    navMeshes = meshes;
    navPathPoints = path;
    navBuiltLayer = -1;
}

bool Renderer::Impl::ensureNavMesh() {
    if (!navMeshes) return false;
    const u64 actorRevision = navMeshes->actorRevision();
    if (navBuiltLayer == i64(debug.navLayer) && navActorRevision == actorRevision) return true;
    navActorRevision = actorRevision;
    navBuiltLayer = debug.navLayer;
    const LyN::Pilot::NavMeshManager* meshes = navMeshes;
    const std::vector<Gear::Vec3>& path = navPathPoints;
    const u32 layer = debug.navLayer;

    struct Vertex {
        f32 position[3];
        u8 color[4];
    };

    std::vector<Vertex> vertices;
    size_t triangles = 0, count = 0;
    for (const LyN::Pilot::NavMesh* m : meshes->meshes()) {
        if (m->layer() != layer) continue;
        count++;
        for (u32 i = 0; i < m->triangleCount(); i++) {
            const LyN::Pilot::Triangle& t = *m->triangle(u16(i));
            const u8 shade = u8((i * 37u) % 50u);
            u8 rgb[3] = {u8(30 + shade), u8(190 + shade / 2), u8(200 + shade / 2)};

            if (t.flags & 8)
                rgb[0] = rgb[1] = rgb[2] = 128;
            else if (t.areaType != 0)
                rgb[0] = 170, rgb[1] = 60, rgb[2] = 220;
            else if (t.mask != 1)
                rgb[0] = 255, rgb[1] = 150, rgb[2] = 40;
            for (u32 k : t.v) {
                const LyN::Pilot::Vec4 p = m->toWorld(m->vertex(k));
                vertices.push_back({{p.x, p.y, p.z}, {rgb[0], rgb[1], rgb[2], 255}});
            }

            triangles++;
        }
    }

    // the path as a ribbon 0.1 m wide, 5 cm over its points, and a post at each point
    std::vector<Vertex> lines;
    auto quad = [&lines](Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 c, Gear::Vec3 d) {
        for (const Gear::Vec3& p : {a, b, c, a, c, d}) lines.push_back({{p.x, p.y, p.z}, {255, 30, 30, 255}});
    };

    const Gear::Vec3 lift{0, 0, 0.05f};
    for (size_t i = 0; i < path.size(); i++) {
        const Gear::Vec3 a = path[i] + lift;
        quad(a + Gear::Vec3{-0.04f, 0, 0}, a + Gear::Vec3{0.04f, 0, 0}, a + Gear::Vec3{0.04f, 0, 0.6f},
             a + Gear::Vec3{-0.04f, 0, 0.6f});
        quad(a + Gear::Vec3{0, -0.04f, 0}, a + Gear::Vec3{0, 0.04f, 0}, a + Gear::Vec3{0, 0.04f, 0.6f},
             a + Gear::Vec3{0, -0.04f, 0.6f});
        if (i + 1 < path.size()) {
            const Gear::Vec3 b = path[i + 1] + lift;
            Gear::Vec3 side{-(b.y - a.y), b.x - a.x, 0};
            const f32 l = Gear::length(side);

            side = l > 0 ? side * (0.05f / l) : Gear::Vec3{0.05f, 0, 0};
            quad(a - side, b - side, b + side, a + side);
        }
    }

    if (!makeCollisionPipeline()) return false;
    const Gear::Mat4 identity;
    auto upload = [&](const std::vector<Vertex>& data, CollisionMesh* out) {
        out->count = u32(data.size());
        out->vertices = data.empty() ? nil
                                     : [device newBufferWithBytes:data.data()
                                                           length:data.size() * sizeof(Vertex)
                                                          options:MTLResourceStorageModeShared];
        copyMatrix(identity, out->model);
    };

    upload(vertices, &navMesh);
    upload(lines, &navPath);
    LOG_INFO("renderer: ZD_SHOW_NAVMESH=%u, %zu meshes, %zu triangles, a path of %zu points", layer, count, triangles,
             path.size());

    return true;
}

void Renderer::Impl::encodeNavMesh(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w,
                                   u32 h) {
    MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = output.colorAttachments[0].texture;
    p.colorAttachments[0].loadAction = MTLLoadActionLoad;
    p.colorAttachments[0].storeAction = MTLStoreActionStore;
    p.depthAttachment.texture = depthRT;  // the G-buffer's depth
    p.depthAttachment.loadAction = MTLLoadActionLoad;
    p.depthAttachment.storeAction = MTLStoreActionStore;  // kept for a pick after the frame
    id<MTLRenderCommandEncoder> enc = beginPass(cb, p, "debug: navmesh");
    const Gear::Mat4 proj = Gear::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
    setPassViewProj(proj, cam.view());
    [enc setRenderPipelineState:collisionPipeline];
    [enc setCullMode:MTLCullModeNone];
    struct Uniforms {
        f32 modelViewProj[16];
        f32 tint[4];
    };

    auto draw = [&](const CollisionMesh& m, bool wire, f32 fill, f32 lines) {
        if (!m.vertices || !m.count) return;
        Uniforms u{};
        worldViewProj(m.model, u.modelViewProj);
        u.tint[0] = wire ? 0.0f : fill;
        u.tint[1] = lines;
        [enc setTriangleFillMode:wire ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
        [enc setVertexBuffer:m.vertices offset:0 atIndex:0];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:m.count];
    };

    [enc setDepthStencilState:debug.navDepthTest ? collisionDepthTest : collisionDepthAlways];
    [enc setDepthBias:-4.0f slopeScale:-2.0f clamp:0];  // over the floors the navmesh lies on
    draw(navMesh, false, 0.35f, 0.0f);
    draw(navMesh, true, 0.0f, 0.8f);
    [enc setDepthStencilState:collisionDepthAlways];
    draw(navPath, false, 1.0f, 0.0f);
    [enc endEncoding];
}

void Renderer::Impl::encodeCollision(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w,
                                     u32 h) {
    MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = output.colorAttachments[0].texture;
    p.colorAttachments[0].loadAction = MTLLoadActionLoad;
    p.colorAttachments[0].storeAction = MTLStoreActionStore;
    p.depthAttachment.texture = depthRT;  // the G-buffer's depth
    p.depthAttachment.loadAction = MTLLoadActionLoad;
    p.depthAttachment.storeAction = MTLStoreActionStore;  // kept for a pick after the frame
    id<MTLRenderCommandEncoder> enc = beginPass(cb, p, "debug: collision");
    const Gear::Mat4 proj = Gear::Mat4::perspective(cam.fovY, f32(w) / f32(std::max(h, 1u)), clipNear, clipFar);
    setPassViewProj(proj, cam.view());
    [enc setRenderPipelineState:collisionPipeline];
    [enc setDepthStencilState:debug.collision == 1 ? collisionDepthTest : collisionDepthAlways];
    [enc setCullMode:MTLCullModeNone];
    [enc setDepthBias:-4.0f slopeScale:-2.0f clamp:0];  // over the surfaces the proxies lie on
    struct Uniforms {
        f32 modelViewProj[16];
        f32 tint[4];
    };

    for (int wire = 0; wire < 2; wire++) {
        [enc setTriangleFillMode:wire ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
        auto draw = [&](const CollisionMesh& m, bool dynamic) {
            if (!m.count) return;
            Uniforms u{};
            if (!dynamic && collisionWorld && m.instanceIndex < collisionWorld->instances.size()) {
                f32 model[16];
                copyMatrix(collisionWorld->instances[m.instanceIndex].matrix.toMat4(), model);
                worldViewProj(model, u.modelViewProj);
            } else
                worldViewProj(m.model, u.modelViewProj);
            u.tint[0] = wire ? 0.0f : 0.22f;
            u.tint[1] = 0.85f;
            [enc setVertexBuffer:m.vertices offset:0 atIndex:0];
            [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
            [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:m.count];
        };

        for (const CollisionMesh& m : collisionMeshes) draw(m, false);
        draw(dynamicCollisionMesh, true);
    }

    [enc endEncoding];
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
                [blit copyFromTexture:envPool[e.pool].texture
                                 sourceSlice:f
                                 sourceLevel:m
                                sourceOrigin:MTLOriginMake(0, 0, 0)
                                  sourceSize:MTLSizeMake(n, n, 1)
                                    toBuffer:buf
                           destinationOffset:size_t(f) * n * n * 4
                      destinationBytesPerRow:n * 4
                    destinationBytesPerImage:size_t(n) * n * 4];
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
        if (writePng(path, image.data(), s * 6, s * 5, true))
            LOG_INFO("renderer: %s's capture in %s", e.name.c_str(), path.c_str());
    }
}

// ZD_SHADOW_DUMP=prefix[:text] (debug): each spot shadow map with a resolution this frame (its
// corner of the slice), of the lights whose object's name contains the text, as a grey image: the
// depths stretched over the range the map holds (black nearest), white where nothing was drawn.
void Renderer::Impl::dumpShadowMaps(const std::string& spec) {
    const size_t colon = spec.find(':');
    const std::string prefix = spec.substr(0, colon), filter = colon == std::string::npos ? "" : spec.substr(colon + 1);
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        const ShadowJob& s = shadowJobs[i];
        const std::string name =
            library && s.light < lightObjects.size() ? library->nameOf(lightObjects[s.light]) : "?";

        if (!s.resolution || (!filter.empty() && name.find(filter) == std::string::npos)) continue;
        const u32 n = s.resolution;
        id<MTLBuffer> buf = [device newBufferWithLength:size_t(n) * n * 4 options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];

        [blit copyFromTexture:shadowMaps
                         sourceSlice:i
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(n, n, 1)
                            toBuffer:buf
                   destinationOffset:0
              destinationBytesPerRow:n * 4
            destinationBytesPerImage:size_t(n) * n * 4];
        [blit endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        const f32* d = static_cast<const f32*>(buf.contents);
        f32 lo = 1, hi = 0;
        for (size_t k = 0; k < size_t(n) * n; k++)
            if (d[k] < 1.0f) lo = std::min(lo, d[k]), hi = std::max(hi, d[k]);
        std::vector<u8> image(size_t(n) * n * 4);
        for (size_t k = 0; k < size_t(n) * n; k++) {
            const u8 v =
                d[k] >= 1.0f ? 255 : u8(std::clamp((d[k] - lo) / std::max(hi - lo, 1e-9f), 0.0f, 1.0f) * 230.0f);
            image[4 * k] = image[4 * k + 1] = image[4 * k + 2] = v;
            image[4 * k + 3] = 255;
        }

        const std::string path = prefix + name + "_" + std::to_string(i) + ".png";
        if (writePng(path, image.data(), n, n, true))
            LOG_INFO("renderer: %s's shadow map (%u texels, the light at %.2f %.2f %.2f) in %s", name.c_str(), n,
                     s.position.x, s.position.y, s.position.z, path.c_str());
    }
}

// ZD_SHADOW_HASH=file (debug): see renderer_impl.h. Each map's corner of its slice is copied to a buffer of its
// own after the frame's shadow pass, and hashed (every 32-bit texel, in order) when the command buffer completes.
void Renderer::Impl::hashShadowMaps(id<MTLCommandBuffer> cb, const char* path) {
    struct Copy {
        id<MTLBuffer> buffer;
        size_t slice;
        u32 resolution;
    };

    auto copies = std::make_shared<std::vector<Copy>>();
    id<MTLBlitCommandEncoder> blit = nil;
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        const ShadowJob& s = shadowJobs[i];
        if (!s.resolution || !shadowLightCollected(s)) continue;  // (the maps the lighting pass reads)
        const u32 n = s.resolution;
        id<MTLBuffer> buffer = [device newBufferWithLength:size_t(n) * n * 4 options:MTLResourceStorageModeShared];
        if (!blit) blit = [cb blitCommandEncoder];
        [blit copyFromTexture:shadowMaps
                         sourceSlice:i
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(n, n, 1)
                            toBuffer:buffer
                   destinationOffset:0
              destinationBytesPerRow:n * 4
            destinationBytesPerImage:size_t(n) * n * 4];
        copies->push_back({buffer, i, n});
    }

    if (blit) [blit endEncoding];
    const u64 frame = shFrameStamp;
    const std::string file = path;
    [cb addCompletedHandler:^(id<MTLCommandBuffer>) {
      static std::mutex mutex;
      static FILE* out = nullptr;
      std::lock_guard<std::mutex> lock(mutex);

      if (!out) out = std::fopen(file.c_str(), "w");
      if (!out) return;
      for (const Copy& c : *copies) {
          const u64* words = static_cast<const u64*>(c.buffer.contents);
          const size_t count = size_t(c.resolution) * c.resolution / 2;
          u64 h = 0x9E3779B97F4A7C15ull;

          for (size_t k = 0; k < count; k++) {
              h = (h ^ words[k]) * 0xBF58476D1CE4E5B9ull;
              h ^= h >> 31;
          }

          std::fprintf(out, "%llu %zu %u %016llx\n", (unsigned long long)frame, c.slice, c.resolution,
                       (unsigned long long)h);
      }

      std::fflush(out);
    }];
}

}  // namespace Host::Render
