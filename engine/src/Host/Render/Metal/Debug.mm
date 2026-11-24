// Debug draws and dumps of the Metal renderer (none of them is part of the game's own frame):
//   ZD_PICK            which draws cover one pixel, logged one line per draw (Renderer::Impl::pick)
//   ZD_SHOW_COLLISION  the collision objects (COB) and the live MOTION shapes over the finished frame
//   ZD_SHOW_NAVMESH    one navmesh layer and a path over the finished frame
//   ZD_ENV_DUMP        each environment light's captured cube as a PNG
//   ZD_SHADOW_DUMP     each spot shadow map as a grey PNG
//   ZD_SHADOW_HASH     a hash of every shadow map after the frame's shadow pass, written to a file
// The printed lines are a contract: the check scripts match them character for character.
// Specified by the comments of the functions below and RendererImpl.h (the switches' state).
#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/Trace.h"

#include <cstdio>
#include <mutex>

#include "CollisionObject/COB.h"
#include "Pilot/NavMeshManager.h"
#include "Render/DebugCollision.h"

namespace Host::Render {

namespace {

// One vertex of the collision and navmesh overlays: a position and the face's tint.
struct OverlayVertex {
    f32 position[3];
    u8 color[4];
};

static_assert(sizeof(OverlayVertex) == 16, "matches CollisionVertex in zd/debug/collision.metal");

// The navmesh overlay's vertex: the same layout as the collision overlay's, a type of its own as it was a local one
// (the compiler's code is the same for both).
struct NavMeshVertex {
    f32 position[3];
    u8 color[4];
};

static_assert(sizeof(NavMeshVertex) == 16, "matches CollisionVertex in zd/debug/collision.metal");

// The overlay shader's constants (zd/debug/collision.metal): the matrix, then tint[0] the fill's alpha and
// tint[1] the wireframe's.
struct OverlayUniforms {
    f32 modelViewProj[16];
    f32 tint[4];
};

struct ColorBytes {
    u8 red;
    u8 green;
    u8 blue;
};

constexpr u8 kOpaqueAlpha = 255;

// The overlays are drawn over the surfaces they lie on: a depth bias pulls them in front.
constexpr f32 kOverlayDepthBias = -4.0f;
constexpr f32 kOverlayDepthSlopeScale = -2.0f;

constexpr u32 kBytesPerTexel = 4;  // BGRA8 or one 32-bit depth

// ZD_PICK
constexpr f32 kParticleNearClipW = 1e-4f;  // a particle corner at or behind the camera plane is skipped
constexpr u32 kParticleQuadVertexCount = 4;  // a particle quad: four corners, two triangles
constexpr f32 kRnmLightmapScaleThreshold = 1.5f;  // lmScale.w above it: the RNM lightmap set (else one lightmap)

// ZD_SHOW_COLLISION: the face tints.
constexpr f32 kGroundAngleDegrees = 47.0f;  // the player's (Puppet_HM_First($38D)_1.reflx)
constexpr f32 kPiRadians = 3.14159265f;
constexpr f32 kDegreesInHalfTurn = 180.0f;
constexpr ColorBytes kCollisionWallColor = {255, 150, 40};
constexpr u8 kCollisionInactiveGrey = 128;
constexpr ColorBytes kCollisionCrossableColor = {80, 140, 255};
constexpr ColorBytes kCollisionGroundColor = {60, 220, 90};
constexpr f32 kCollisionFillAlpha = 0.22f;
constexpr f32 kCollisionLineAlpha = 0.85f;

// ZD_SHOW_NAVMESH: the triangle tints, the path's ribbon and its posts.
constexpr u32 kNavShadeStride = 37u;  // the shade steps by this much from one triangle to the next ...
constexpr u32 kNavShadeRange = 50u;  // ... and wraps at this
constexpr u32 kNavTealRed = 30;
constexpr u32 kNavTealGreen = 190;
constexpr u32 kNavTealBlue = 200;
constexpr int kNavTriangleImpassableFlag = 8;  // Triangle::flags bit 3
constexpr u8 kNavImpassableGrey = 128;
constexpr ColorBytes kNavAreaColor = {170, 60, 220};  // the area type isn't 0: purple
constexpr ColorBytes kNavMaskColor = {255, 150, 40};  // the mask byte isn't 1: orange
constexpr u8 kNavPathRed = 255;
constexpr u8 kNavPathGreen = 30;
constexpr u8 kNavPathBlue = 30;
constexpr f32 kNavPathLift = 0.05f;  // the path rides 5 cm over its points
constexpr f32 kNavPostHalfWidth = 0.04f;  // a post is 8 cm wide ...
constexpr f32 kNavPostHeight = 0.6f;  // ... and 0.6 m tall
constexpr f32 kNavRibbonHalfWidth = 0.05f;  // the ribbon between two points is 0.1 m wide
constexpr f32 kNavFillAlpha = 0.35f;
constexpr f32 kNavLineAlpha = 0.8f;

// ZD_ENV_DUMP
constexpr u32 kCubeFaceCount = 6;  // +X -X +Y -Y +Z -Z
constexpr u32 kEnvCaptureLevelCount = 5;

// ZD_SHADOW_DUMP
constexpr u8 kShadowDumpWhite = 255;  // nothing was drawn there
constexpr f32 kShadowDumpDepthGreyRange = 230.0f;  // the depths stretch over 0..230 (black nearest)
constexpr f32 kShadowDumpMinimumSpan = 1e-9f;

// ZD_SHADOW_HASH: a splitmix64-style mix of every 64-bit word (two texels) of a map.
constexpr u64 kShadowHashSeed = 0x9E3779B97F4A7C15ull;
constexpr u64 kShadowHashMultiplier = 0xBF58476D1CE4E5B9ull;
constexpr u32 kShadowHashShift = 31;
constexpr u32 kTexelsPerHashWord = 2;

}  // namespace

// This function stays whole: its passes are one Metal frame in sequence (the depth-tested draws, then the
// ones without the test, each in the draw list's order) and the report below reads what they wrote.
void Renderer::Impl::pick(const Camera& camera, u32 width, u32 height, u32 x, u32 y,
                          const std::vector<DrawItem>& extra) {
    if (!pickPipeline) {
        NSError* error = nil;
        MTLRenderPipelineDescriptor* pipelineDescriptor = [MTLRenderPipelineDescriptor new];
        pipelineDescriptor.vertexFunction = fn("rabbids/basic", "GM_vs_Main");
        pipelineDescriptor.fragmentFunction = fn("editor/picking_Rendering", "PS_Picking");
        pipelineDescriptor.vertexDescriptor = gbufferVertexDescriptor;
        pipelineDescriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
        pickPipeline = [device newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
        if (!pickPipeline) {
            LOG_ERROR("pick pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }

    // every visible draw of every list, with the name of the pass it belongs to
    std::vector<std::pair<const DrawItem*, const char*>> drawList;
    auto addItems = [&](const std::vector<DrawItem>& list, const char* passName) {
        for (const DrawItem& item : list)
            if (lodShown(item) && sectorVisible(item)) drawList.push_back({&item, passName});
    };

    addItems(opaque, "opaque");
    addItems(mask, "alpha test");
    addItems(sfxOpaque, "SplashRabbids G-buffer");
    addItems(decals, "decal");
    addItems(skies, "sky");
    addItems(smogItems, "smog volume");
    addItems(blend, "forward");
    addItems(refractionItems, "refraction (perturbation texture)");
    addItems(ldrBloomItems, "LDR bloom (the bloom batch buffer)");
    addItems(postProcessMaskItems, "post-process mask (the mask texture)");
    addItems(extra, "mesh particle");
    id<MTLBuffer> hits = [device newBufferWithLength:std::max<size_t>(drawList.size(), 1) * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
    std::memset(hits.contents, 0, hits.length);
    FrameUniforms frameUniforms{};
    const Gear::Mat4 proj =
        Gear::Mat4::perspective(camera.fovY, f32(width) / f32(std::max(height, 1u)), clipNear, clipFar);

    copyMatrix(proj * camera.view(), frameUniforms.viewProj);
    setPassViewProj(proj, camera.view());
    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.depthAttachment.texture = depthRT;
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;

    passDescriptor.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:passDescriptor];
    MTLDepthStencilDescriptor* depthDescriptor = [MTLDepthStencilDescriptor new];
    depthDescriptor.depthCompareFunction = MTLCompareFunctionLessEqual;  // the surface that wrote the depth passes too
    depthDescriptor.depthWriteEnabled = NO;
    [encoder setRenderPipelineState:pickPipeline];
    [encoder setDepthStencilState:[device newDepthStencilStateWithDescriptor:depthDescriptor]];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setScissorRect:MTLScissorRect{x, y, 1, 1}];
    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentBuffer:hits offset:0 atIndex:3];
    FrameStats unused;
    for (u32 i = 0; i < drawList.size(); i++) {
        const DrawItem& item = *drawList[i].first;
        DrawUniforms drawUniforms = item.uniforms;
        worldViewProj(drawUniforms.model, drawUniforms.modelViewProj);
        [encoder setVertexBytes:&drawUniforms length:sizeof(DrawUniforms) atIndex:2];
        const u32 drawId = i * 2;  // bit 0: passes the depth test
        [encoder setFragmentBytes:&drawId length:sizeof(drawId) atIndex:4];
        drawIndexed(encoder, item, unused);
    }

    // The transparent draws again without the depth test: SplashRabbids vertex shaders can move
    // vertices (noise), so their depth may not match the plain transform
    depthDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
    [encoder setDepthStencilState:[device newDepthStencilStateWithDescriptor:depthDescriptor]];
    for (u32 i = 0; i < drawList.size(); i++) {
        const DrawItem& item = *drawList[i].first;
        if (item.material->alpha != LyN::K3D::AlphaMode::Blend && !item.material->sfx && !item.material->smog) continue;
        DrawUniforms drawUniforms = item.uniforms;
        worldViewProj(drawUniforms.model, drawUniforms.modelViewProj);
        [encoder setVertexBytes:&drawUniforms length:sizeof(DrawUniforms) atIndex:2];
        const u32 drawId = i * 2 + 1;
        [encoder setFragmentBytes:&drawId length:sizeof(drawId) atIndex:4];
        drawIndexed(encoder, item, unused);
    }

    [encoder endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    const u32* hit = static_cast<const u32*>(hits.contents);
    Gear::traceWrite(Gear::Channel::Pick, "pick %u,%u:\n", x, y);

    // Particle quads covering the pixel (on the CPU, without the depth test)
    if (particleWorld) {
        std::vector<LyN::Particles::ParticleVertex> quads;
        std::vector<LyN::Particles::ParticleBatch> batches;
        const Gear::Vec3 forward = camera.forward();
        const Gear::Vec3 right = camera.right();

        particleWorld->build(camera.position, right, Gear::cross(right, forward), forward, quads, batches);
        const Gear::Mat4 viewProj = proj * camera.view();

        // the picked pixel's centre in normalised device coordinates
        const f32 pixelX = (f32(x) + 0.5f) / f32(width) * 2 - 1;
        const f32 pixelY = 1 - (f32(y) + 0.5f) / f32(height) * 2;
        auto toScreen = [&](const LyN::Particles::ParticleVertex& vertex, f32& screenX, f32& screenY) {
            const f32 worldX = vertex.position[0];
            const f32 worldY = vertex.position[1];
            const f32 worldZ = vertex.position[2];
            const f32 clipX = viewProj.at(0, 0) * worldX + viewProj.at(0, 1) * worldY + viewProj.at(0, 2) * worldZ +
                              viewProj.at(0, 3);
            const f32 clipY = viewProj.at(1, 0) * worldX + viewProj.at(1, 1) * worldY + viewProj.at(1, 2) * worldZ +
                              viewProj.at(1, 3);
            const f32 clipW = viewProj.at(3, 0) * worldX + viewProj.at(3, 1) * worldY + viewProj.at(3, 2) * worldZ +
                              viewProj.at(3, 3);

            if (clipW <= kParticleNearClipW) return false;
            screenX = clipX / clipW;
            screenY = clipY / clipW;
            return true;
        };

        // the pixel is inside the triangle (a, b, c) when the three edge functions have one sign
        auto pixelInTriangle = [&](const f32* cornerA, const f32* cornerB, const f32* cornerC) {
            auto edgeFunction = [&](const f32* from, const f32* to) {
                return (to[0] - from[0]) * (pixelY - from[1]) - (to[1] - from[1]) * (pixelX - from[0]);
            };

            const f32 edge0 = edgeFunction(cornerA, cornerB);
            const f32 edge1 = edgeFunction(cornerB, cornerC);
            const f32 edge2 = edgeFunction(cornerC, cornerA);

            return (edge0 >= 0 && edge1 >= 0 && edge2 >= 0) || (edge0 <= 0 && edge1 <= 0 && edge2 <= 0);
        };

        for (const LyN::Particles::ParticleBatch& batch : batches) {
            u32 covering = 0;
            for (u32 quad = 0; quad + kParticleQuadVertexCount - 1 < batch.vertexCount;
                 quad += kParticleQuadVertexCount) {
                f32 corners[kParticleQuadVertexCount][2];
                bool onScreen = true;
                for (u32 k = 0; k < kParticleQuadVertexCount; k++)
                    onScreen = onScreen && toScreen(quads[batch.firstVertex + quad + k], corners[k][0], corners[k][1]);
                if (onScreen && (pixelInTriangle(corners[0], corners[1], corners[2]) ||
                                 pixelInTriangle(corners[0], corners[2], corners[3])))
                    covering++;
            }

            if (covering && library)
                Gear::traceWrite(Gear::Channel::Pick,
                                 "  particles              %-40s %-36s %u quads, orientation %u, zList %u\n",
                                 library->nameOf(batch.system->objectKey).c_str(),
                                 library->nameOf(batch.emitter->element.pamKey).c_str(), covering,
                                 batch.emitter->def->orientation, batch.system->zList);
        }
    }

    // the report: one line per draw the pixel hit
    for (u32 i = 0; i < drawList.size(); i++) {
        if (!hit[i]) continue;
        const DrawItem& item = *drawList[i].first;
        const GpuMaterial& material = *item.material;
        std::string what = material.sfx ? Gear::format("SplashRabbids blend %u", material.sfx->p.blendMode)
                                        : Gear::format("alpha %d blend %u flags %03X", int(material.alpha),
                                                       material.blendMode, material.forwardFlags);

        // how the draw is lit: lightmap(s), spherical harmonics, or the ambient colour only
        // (a nested ternary: an if chain compiles to other instructions, so the original's shape stays)
        what += item.uniforms.lmScale[3] > 0
                    ? Gear::format(", %s x%.2f %.2f %.2f + %.2f %.2f %.2f",
                                   item.uniforms.lmScale[3] > kRnmLightmapScaleThreshold ? "RNM lightmaps" : "lightmap",
                                   item.uniforms.lmScale[0], item.uniforms.lmScale[1], item.uniforms.lmScale[2],
                                   item.uniforms.lmOffset[0], item.uniforms.lmOffset[1], item.uniforms.lmOffset[2])
                : item.uniforms.params[0] > 0
                    ? Gear::format(", SH %.2f %.2f %.2f", item.uniforms.sh[0], item.uniforms.sh[1], item.uniforms.sh[2])
                    : std::string(", ambient only");

        // its precomputed-light group and the factor this frame scales it by (0x529FF0, 0x5AF630)
        if (item.uniforms.lmScale[3] > 0 || item.uniforms.params[0] > 0)
            what += Gear::format(" (precomputed group %u x%.2f)", unsigned(item.precompGroup), precompFactor(item));
        if (item.cull) what += item.cull == 1 ? ", back faces culled" : ", back faces culled (mirrored)";
        if (item.spotShadow) what += item.spotShadow == 1 ? ", spot shadows: depth batch" : ", spot shadows: material";
        Gear::traceWrite(Gear::Channel::Pick,
                         "  %-22s %-40s %-36s layer %d, zList %u, %s, centre %.1f %.1f %.1f r %.1f%s\n",
                         drawList[i].second, library ? library->nameOf(item.objectKey).c_str() : "",
                         library ? library->nameOf(item.mtaKey).c_str() : "", item.layer, item.zList, what.c_str(),
                         item.center.x, item.center.y, item.center.z, item.radius,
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

    const f32 wallCos = std::cos(kGroundAngleDegrees * kPiRadians / kDegreesInHalfTurn);
    size_t triangles = 0;
    for (const LyN::CollisionObject::Instance& instance : world->instances) {
        const LyN::CollisionObject::Geometry& geometry = *instance.geometry;
        std::vector<OverlayVertex> vertices;
        vertices.reserve(size_t(geometry.triangleCount) * 3);
        for (u32 elementIndex = 0; elementIndex < geometry.elements.size(); elementIndex++) {
            const LyN::CollisionObject::Geometry::Element& element = geometry.elements[elementIndex];
            for (u32 triangleIndex = 0; triangleIndex < element.triangles.size(); triangleIndex++) {
                const auto& triangle = element.triangles[triangleIndex];
                const Gear::Vec3 pointA = geometry.points[triangle[0]];
                const Gear::Vec3 pointB = geometry.points[triangle[1]];
                const Gear::Vec3 pointC = geometry.points[triangle[2]];
                const Gear::Vec3 localNormal = triangleIndex < element.normals.size()
                                                   ? element.normals[triangleIndex]
                                                   : Gear::cross(pointB - pointA, pointC - pointA);
                const Gear::Vec3 normal = Gear::normalize(LyN::Math::mulVector(instance.matrix, localNormal));
                u8 color[3] = {kCollisionWallColor.red, kCollisionWallColor.green, kCollisionWallColor.blue};

                if (!instance.active) {
                    color[0] = color[1] = color[2] = kCollisionInactiveGrey;
                } else if (instance.cob.crossable) {
                    color[0] = kCollisionCrossableColor.red;
                    color[1] = kCollisionCrossableColor.green;
                    color[2] = kCollisionCrossableColor.blue;
                } else if (std::fabs(normal.z) >= wallCos) {
                    // ground
                    color[0] = kCollisionGroundColor.red;
                    color[1] = kCollisionGroundColor.green;
                    color[2] = kCollisionGroundColor.blue;
                }

                for (const Gear::Vec3& point : {pointA, pointB, pointC})
                    vertices.push_back({{point.x, point.y, point.z}, {color[0], color[1], color[2], kOpaqueAlpha}});
            }
        }

        if (vertices.empty()) continue;
        CollisionMesh mesh;
        mesh.instanceIndex = &instance - world->instances.data();
        mesh.vertices = [device newBufferWithBytes:vertices.data()
                                            length:vertices.size() * sizeof(OverlayVertex)
                                           options:MTLResourceStorageModeShared];
        mesh.count = u32(vertices.size());
        copyMatrix(instance.matrix.toMat4(), mesh.model);
        collisionMeshes.push_back(mesh);
        triangles += vertices.size() / 3;
    }

    if (!makeCollisionPipeline()) {
        collisionMeshes.clear();
        return false;
    }

    Gear::traceWrite(Gear::Channel::ShowCollision,
                     "renderer: ZD_SHOW_COLLISION=%u, %zu collision objects, %zu triangles, %u dynamic triangles\n",
                     debug.collision, collisionMeshes.size(), triangles, dynamicCollisionMesh.count / 3);
    return ready();
}

// The overlays' pipeline (zd/debug/collision.metal): a tinted fill or a wireframe, blended over
// the frame, with or without the scene's depth.
bool Renderer::Impl::makeCollisionPipeline() {
    if (collisionPipeline) return true;
    NSError* error = nil;
    MTLRenderPipelineDescriptor* pipelineDescriptor = [MTLRenderPipelineDescriptor new];
    pipelineDescriptor.vertexFunction = fn("zd/debug/collision", "vs_Collision");
    pipelineDescriptor.fragmentFunction = fn("zd/debug/collision", "ps_Collision");
    pipelineDescriptor.colorAttachments[0].pixelFormat = MTLPixelFormat(kColorFormat);
    pipelineDescriptor.colorAttachments[0].blendingEnabled = YES;
    pipelineDescriptor.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pipelineDescriptor.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pipelineDescriptor.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
    pipelineDescriptor.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
    pipelineDescriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
    collisionPipeline = [device newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
    if (!collisionPipeline) {
        LOG_ERROR("collision pipeline: %s", error.localizedDescription.UTF8String);
        return false;
    }

    MTLDepthStencilDescriptor* depthDescriptor = [MTLDepthStencilDescriptor new];
    depthDescriptor.depthCompareFunction = MTLCompareFunctionLessEqual;
    depthDescriptor.depthWriteEnabled = NO;
    collisionDepthTest = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
    collisionDepthAlways = [device newDepthStencilStateWithDescriptor:depthDescriptor];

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

    std::vector<NavMeshVertex> vertices;
    size_t triangles = 0;
    size_t meshCount = 0;

    for (const LyN::Pilot::NavMesh* mesh : meshes->meshes()) {
        if (mesh->layer() != layer) continue;
        meshCount++;
        for (u32 i = 0; i < mesh->triangleCount(); i++) {
            const LyN::Pilot::Triangle& triangle = *mesh->triangle(u16(i));
            const u8 shade = u8((i * kNavShadeStride) % kNavShadeRange);
            u8 color[3] = {u8(kNavTealRed + shade), u8(kNavTealGreen + shade / 2), u8(kNavTealBlue + shade / 2)};

            if (triangle.flags & kNavTriangleImpassableFlag) {
                color[0] = color[1] = color[2] = kNavImpassableGrey;
            } else if (triangle.areaType != 0) {
                color[0] = kNavAreaColor.red;
                color[1] = kNavAreaColor.green;
                color[2] = kNavAreaColor.blue;
            } else if (triangle.mask != 1) {
                color[0] = kNavMaskColor.red;
                color[1] = kNavMaskColor.green;
                color[2] = kNavMaskColor.blue;
            }

            for (u32 vertexIndex : triangle.v) {
                const LyN::Pilot::Vec4 point = mesh->toWorld(mesh->vertex(vertexIndex));
                vertices.push_back({{point.x, point.y, point.z}, {color[0], color[1], color[2], kOpaqueAlpha}});
            }

            triangles++;
        }
    }

    // the path as a ribbon 0.1 m wide, 5 cm over its points, and a post at each point
    std::vector<NavMeshVertex> lines;
    auto quad = [&lines](Gear::Vec3 cornerA, Gear::Vec3 cornerB, Gear::Vec3 cornerC, Gear::Vec3 cornerD) {
        for (const Gear::Vec3& point : {cornerA, cornerB, cornerC, cornerA, cornerC, cornerD})
            lines.push_back({{point.x, point.y, point.z}, {kNavPathRed, kNavPathGreen, kNavPathBlue, kOpaqueAlpha}});
    };

    const Gear::Vec3 lift{0, 0, kNavPathLift};
    for (size_t i = 0; i < path.size(); i++) {
        const Gear::Vec3 from = path[i] + lift;

        // the post at the point: two crossed quads
        quad(from + Gear::Vec3{-kNavPostHalfWidth, 0, 0}, from + Gear::Vec3{kNavPostHalfWidth, 0, 0},
             from + Gear::Vec3{kNavPostHalfWidth, 0, kNavPostHeight},
             from + Gear::Vec3{-kNavPostHalfWidth, 0, kNavPostHeight});
        quad(from + Gear::Vec3{0, -kNavPostHalfWidth, 0}, from + Gear::Vec3{0, kNavPostHalfWidth, 0},
             from + Gear::Vec3{0, kNavPostHalfWidth, kNavPostHeight},
             from + Gear::Vec3{0, -kNavPostHalfWidth, kNavPostHeight});

        // the ribbon to the next point
        if (i + 1 < path.size()) {
            const Gear::Vec3 to = path[i + 1] + lift;
            Gear::Vec3 side{-(to.y - from.y), to.x - from.x, 0};
            const f32 sideLength = Gear::length(side);

            side = sideLength > 0 ? side * (kNavRibbonHalfWidth / sideLength) : Gear::Vec3{kNavRibbonHalfWidth, 0, 0};
            quad(from - side, to - side, to + side, from + side);
        }
    }

    if (!makeCollisionPipeline()) return false;
    const Gear::Mat4 identity;
    auto upload = [&](const std::vector<NavMeshVertex>& data, CollisionMesh* out) {
        out->count = u32(data.size());
        out->vertices = data.empty() ? nil
                                     : [device newBufferWithBytes:data.data()
                                                           length:data.size() * sizeof(NavMeshVertex)
                                                          options:MTLResourceStorageModeShared];
        copyMatrix(identity, out->model);
    };

    upload(vertices, &navMesh);
    upload(lines, &navPath);
    Gear::traceWrite(Gear::Channel::ShowNavMesh,
                     "renderer: ZD_SHOW_NAVMESH=%u, %zu meshes, %zu triangles, a path of %zu points\n", layer,
                     meshCount, triangles, path.size());

    return true;
}

void Renderer::Impl::encodeNavMesh(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                   const Camera& camera, u32 width, u32 height) {
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = output.colorAttachments[0].texture;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.depthAttachment.texture = depthRT;  // the G-buffer's depth
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;  // kept for a pick after the frame
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "debug: navmesh");
    const Gear::Mat4 proj =
        Gear::Mat4::perspective(camera.fovY, f32(width) / f32(std::max(height, 1u)), clipNear, clipFar);

    setPassViewProj(proj, camera.view());
    [encoder setRenderPipelineState:collisionPipeline];
    [encoder setCullMode:MTLCullModeNone];

    auto draw = [&](const CollisionMesh& mesh, bool wire, f32 fillAlpha, f32 lineAlpha) {
        if (!mesh.vertices || !mesh.count) return;
        OverlayUniforms uniforms{};
        worldViewProj(mesh.model, uniforms.modelViewProj);
        uniforms.tint[0] = wire ? 0.0f : fillAlpha;
        uniforms.tint[1] = lineAlpha;
        [encoder setTriangleFillMode:wire ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
        [encoder setVertexBuffer:mesh.vertices offset:0 atIndex:0];
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
        [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:mesh.count];
    };

    [encoder setDepthStencilState:debug.navDepthTest ? collisionDepthTest : collisionDepthAlways];
    [encoder setDepthBias:kOverlayDepthBias slopeScale:kOverlayDepthSlopeScale clamp:0];  // over the floors it lies on
    draw(navMesh, false, kNavFillAlpha, 0.0f);
    draw(navMesh, true, 0.0f, kNavLineAlpha);
    [encoder setDepthStencilState:collisionDepthAlways];
    draw(navPath, false, 1.0f, 0.0f);
    [encoder endEncoding];
}

void Renderer::Impl::encodeCollision(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                     const Camera& camera, u32 width, u32 height) {
    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = output.colorAttachments[0].texture;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.depthAttachment.texture = depthRT;  // the G-buffer's depth
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;  // kept for a pick after the frame
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "debug: collision");
    const Gear::Mat4 proj =
        Gear::Mat4::perspective(camera.fovY, f32(width) / f32(std::max(height, 1u)), clipNear, clipFar);

    setPassViewProj(proj, camera.view());
    [encoder setRenderPipelineState:collisionPipeline];
    [encoder setDepthStencilState:debug.collision == 1 ? collisionDepthTest : collisionDepthAlways];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setDepthBias:kOverlayDepthBias
               slopeScale:kOverlayDepthSlopeScale
                    clamp:0];  // over the surfaces the proxies lie on

    // the fill first (wire 0), then the wireframe (wire 1)
    for (int wire = 0; wire < 2; wire++) {
        [encoder setTriangleFillMode:wire ? MTLTriangleFillModeLines : MTLTriangleFillModeFill];
        auto draw = [&](const CollisionMesh& mesh, bool dynamic) {
            if (!mesh.count) return;
            OverlayUniforms uniforms{};
            if (!dynamic && collisionWorld && mesh.instanceIndex < collisionWorld->instances.size()) {
                f32 model[16];
                copyMatrix(collisionWorld->instances[mesh.instanceIndex].matrix.toMat4(), model);
                worldViewProj(model, uniforms.modelViewProj);
            } else {
                worldViewProj(mesh.model, uniforms.modelViewProj);
            }

            uniforms.tint[0] = wire ? 0.0f : kCollisionFillAlpha;
            uniforms.tint[1] = kCollisionLineAlpha;
            [encoder setVertexBuffer:mesh.vertices offset:0 atIndex:0];
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:1];
            [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:1];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:mesh.count];
        };

        for (const CollisionMesh& mesh : collisionMeshes) draw(mesh, false);
        draw(dynamicCollisionMesh, true);
    }

    [encoder endEncoding];
}

// ZD_ENV_DUMP=prefix (debug): each environment light's captured cube as rows of the faces
// +X -X +Y -Y +Z -Z, one row per level (enlarged), to <prefix><light index>.png.
void Renderer::Impl::dumpEnvCaptures(const std::string& prefix) {
    const u32 size = kEnvCaptureSize;
    for (const EnvLight& light : envLights) {
        if (light.baked || light.pool < 0 || envPool[light.pool].serial != light.serial) continue;
        std::vector<u8> image(size_t(size) * kCubeFaceCount * size * kEnvCaptureLevelCount * kBytesPerTexel);
        for (u32 level = 0; level < kEnvCaptureLevelCount; level++) {
            const u32 levelSize = size >> level;
            id<MTLBuffer> buffer =
                [device newBufferWithLength:size_t(levelSize) * levelSize * kBytesPerTexel * kCubeFaceCount
                                    options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];

            for (u32 face = 0; face < kCubeFaceCount; face++) {
                [blit copyFromTexture:envPool[light.pool].texture
                                 sourceSlice:face
                                 sourceLevel:level
                                sourceOrigin:MTLOriginMake(0, 0, 0)
                                  sourceSize:MTLSizeMake(levelSize, levelSize, 1)
                                    toBuffer:buffer
                           destinationOffset:size_t(face) * levelSize * levelSize * kBytesPerTexel
                      destinationBytesPerRow:levelSize * kBytesPerTexel
                    destinationBytesPerImage:size_t(levelSize) * levelSize * kBytesPerTexel];
            }

            [blit endEncoding];
            [commandBuffer commit];
            [commandBuffer waitUntilCompleted];
            const u8* source = static_cast<const u8*>(buffer.contents);
            for (u32 face = 0; face < kCubeFaceCount; face++)
                for (u32 y = 0; y < size; y++)
                    for (u32 x = 0; x < size; x++)
                        std::memcpy(&image[((size_t(level) * size + y) * size * kCubeFaceCount + face * size + x) *
                                           kBytesPerTexel],
                                    source + (size_t(face) * levelSize * levelSize + size_t(y >> level) * levelSize +
                                              (x >> level)) *
                                                 kBytesPerTexel,
                                    kBytesPerTexel);
        }

        const std::string path = prefix + std::to_string(light.light) + ".png";
        if (writePng(path, image.data(), size * kCubeFaceCount, size * kEnvCaptureLevelCount, true))
            Gear::traceWrite(Gear::Channel::EnvDump, "renderer: %s's capture in %s\n", light.name.c_str(),
                             path.c_str());
    }
}

// ZD_SHADOW_DUMP=prefix[:text] (debug): each spot shadow map with a resolution this frame (its
// corner of the slice), of the lights whose object's name contains the text, as a grey image: the
// depths stretched over the range the map holds (black nearest), white where nothing was drawn.
void Renderer::Impl::dumpShadowMaps(const std::string& spec) {
    const size_t colon = spec.find(':');
    const std::string prefix = spec.substr(0, colon);
    const std::string filter = colon == std::string::npos ? "" : spec.substr(colon + 1);

    for (size_t i = 0; i < shadowJobs.size(); i++) {
        const ShadowJob& job = shadowJobs[i];
        const std::string name =
            library && job.light < lightObjects.size() ? library->nameOf(lightObjects[job.light]) : "?";

        if (!job.resolution || (!filter.empty() && name.find(filter) == std::string::npos)) continue;
        const u32 resolution = job.resolution;
        id<MTLBuffer> buffer = [device newBufferWithLength:size_t(resolution) * resolution * kBytesPerTexel
                                                   options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
        id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];

        [blit copyFromTexture:shadowMaps
                         sourceSlice:i
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(resolution, resolution, 1)
                            toBuffer:buffer
                   destinationOffset:0
              destinationBytesPerRow:resolution * kBytesPerTexel
            destinationBytesPerImage:size_t(resolution) * resolution * kBytesPerTexel];
        [blit endEncoding];
        [commandBuffer commit];
        [commandBuffer waitUntilCompleted];
        const f32* depths = static_cast<const f32*>(buffer.contents);
        f32 lowest = 1;
        f32 highest = 0;

        for (size_t k = 0; k < size_t(resolution) * resolution; k++)
            if (depths[k] < 1.0f) lowest = std::min(lowest, depths[k]), highest = std::max(highest, depths[k]);
        std::vector<u8> image(size_t(resolution) * resolution * kBytesPerTexel);
        for (size_t k = 0; k < size_t(resolution) * resolution; k++) {
            const u8 grey =
                depths[k] >= 1.0f
                    ? kShadowDumpWhite
                    : u8(std::clamp((depths[k] - lowest) / std::max(highest - lowest, kShadowDumpMinimumSpan), 0.0f,
                                    1.0f) *
                         kShadowDumpDepthGreyRange);

            image[kBytesPerTexel * k] = image[kBytesPerTexel * k + 1] = image[kBytesPerTexel * k + 2] = grey;
            image[kBytesPerTexel * k + 3] = 255;
        }

        const std::string path = prefix + name + "_" + std::to_string(i) + ".png";
        if (writePng(path, image.data(), resolution, resolution, true))
            Gear::traceWrite(Gear::Channel::ShadowDump,
                             "renderer: %s's shadow map (%u texels, the light at %.2f %.2f %.2f) in %s\n", name.c_str(),
                             resolution, job.position.x, job.position.y, job.position.z, path.c_str());
    }
}

// ZD_SHADOW_HASH=file (debug): see RendererImpl.h. Each map's corner of its slice is copied to a buffer of its
// own after the frame's shadow pass, and hashed (every 32-bit texel, in order) when the command buffer completes.
void Renderer::Impl::hashShadowMaps(id<MTLCommandBuffer> commandBuffer, const char* path) {
    struct Copy {
        id<MTLBuffer> buffer;
        size_t slice;
        u32 resolution;
    };

    auto copies = std::make_shared<std::vector<Copy>>();
    id<MTLBlitCommandEncoder> blit = nil;
    for (size_t i = 0; i < shadowJobs.size(); i++) {
        const ShadowJob& job = shadowJobs[i];
        if (!job.resolution || !shadowLightCollected(job)) continue;  // (the maps the lighting pass reads)
        const u32 resolution = job.resolution;
        id<MTLBuffer> buffer = [device newBufferWithLength:size_t(resolution) * resolution * kBytesPerTexel
                                                   options:MTLResourceStorageModeShared];

        if (!blit) blit = [commandBuffer blitCommandEncoder];
        [blit copyFromTexture:shadowMaps
                         sourceSlice:i
                         sourceLevel:0
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(resolution, resolution, 1)
                            toBuffer:buffer
                   destinationOffset:0
              destinationBytesPerRow:resolution * kBytesPerTexel
            destinationBytesPerImage:size_t(resolution) * resolution * kBytesPerTexel];
        copies->push_back({buffer, i, resolution});
    }

    if (blit) [blit endEncoding];
    const u64 frame = shFrameStamp;
    const std::string file = path;
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) {
      static std::mutex mutex;
      static FILE* out = nullptr;
      std::lock_guard<std::mutex> lock(mutex);

      if (!out) out = std::fopen(file.c_str(), "w");
      if (!out) return;
      for (const Copy& copy : *copies) {
          const u64* words = static_cast<const u64*>(copy.buffer.contents);
          const size_t count = size_t(copy.resolution) * copy.resolution / kTexelsPerHashWord;
          u64 hash = kShadowHashSeed;

          for (size_t k = 0; k < count; k++) {
              hash = (hash ^ words[k]) * kShadowHashMultiplier;
              hash ^= hash >> kShadowHashShift;
          }

          std::fprintf(out, "%llu %zu %u %016llx\n", (unsigned long long)frame, copy.slice, copy.resolution,
                       (unsigned long long)hash);
      }

      std::fflush(out);
    }];
}

}  // namespace Host::Render
