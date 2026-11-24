// Effects: the light shaft mesh, the lens flares and the refraction perturbation pass.
// The shaft mesh is the cone of K3D_ShaftVisual built once at the renderer's start; the lens flares are the
// .lns modifiers' flares: placing them, their occlusion queries (drawn at the end of the G-buffer pass), their
// visibility easing and their screen-space sprites; the refraction pass draws the K3D_material_Refraction
// layers into the perturbation texture the post chain reads.
// Types of the flares' constants and the refraction's: PostEffects.h. Specified by docs/formats/render_order.md and
// deviations.md #3 (the lens dirt).
#include "Render/Metal/RendererImpl.h"

#include "Gear/Math/Random.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// The shaft mesh's layout and slices (K3D_ShaftVisual, 0x4C6190)
constexpr int kFloats = 10;                 // position, normal, UV0, UV1
constexpr int kPlaneSlices = 20;            // planes through the apex at x = -1..1, then 20 at z = -1..1
constexpr f32 kLastPlaneSlice = 19.0f;      // the plane positions run over 0..19 of the 20 slices
constexpr int kSquareSlices = 40;           // squares across the axis at y = 0.025..1
constexpr f32 kSquareSpacing = 0.025f;      // the distance of two squares along the axis
constexpr f32 kWalkStep = 0.025f;           // the largest step of the UV0 random walk after a slice
constexpr u32 kScrollDirectionCount = 3;    // UV1 cycles through three scroll directions
constexpr int kTriangleCorners = 3;

// UV0 of the planes' fixed pattern (u; v is 0, 0.5 or 1 for apex, middle, far end)
constexpr f32 kPlaneMiddleNearU = 0.125f;
constexpr f32 kPlaneMiddleFarU = 0.375f;
constexpr f32 kPlaneEndNearU = 0.25f;
constexpr f32 kPlaneEndFarU = 0.75f;

// The lens dirt's restore pass: the threads of a group in x and y
constexpr NSUInteger kDirtRestoreGroupSize = 16;

// Lens flares: the occlusion cube and the flare flags (LyN/K3D/LensFlare.h)
constexpr int kCubeCorners = 8;             // the helper cube's corners
constexpr int kCubeCornerFloats = 32;       // 8 corners of 4 floats (GpuLensFlare.cube)
constexpr NSUInteger kCubeVertexCount = 36;  // the cube as 12 triangles
constexpr u32 kFlareTakeFirstValueFlag = 0x40;  // the first frame it is drawn takes the visibility at once (0xC13C60)
constexpr u32 kFlareFadeInFlag = 2;  // fade in with distance
constexpr u32 kFlareFadeOutFlag = 4;  // fade out with distance
constexpr u32 kElementFaceLightFlag = 1;  // an element turned to face the light
constexpr u32 kElementSizeByDistanceFlag = 2;  // size, aspect and alpha lerp by the light's distance from the
constexpr u32 kElementAspectByDistanceFlag = 4;  // screen centre
constexpr u32 kElementAlphaByDistanceFlag = 8;
constexpr u32 kElementWorldSizeFlag = 0x20;  // the size is in metres

// A flare element's maths
constexpr f32 kRadiansPerDegree = 0.017453292f;
constexpr f32 kSquareRootOfTwo = 1.4142135f;  // the distance from the screen centre to a corner
constexpr f32 kLensBufferScale = 0.25f;  // the lens buffer is merged in packed RGB10A2 units like the bloom
constexpr f32 kColourByteRange = 255.0f;
constexpr f32 kMinElementAlpha = 1.0f / 255.0f;  // the original skips elements under 1/255
constexpr u32 kColourByteMask = 0xFF;
constexpr int kGreenShift = 8;
constexpr int kBlueShift = 16;

// The encoder's slots
constexpr NSUInteger kFrameUniformsSlot = 1;  // FrameUniforms
constexpr NSUInteger kDrawUniformsSlot = 2;  // the pass's own constants, vertex and fragment
constexpr NSUInteger kFlareVisibilitySlot = 3;  // the flares' visibility (vertex buffer, compute buffer)
constexpr NSUInteger kFlareHitsComputeSlot = 4;  // the occlusion results, read by the visibility pass
constexpr NSUInteger kFlareHitsFragmentSlot = 3;  // the occlusion results, written by the query pass
constexpr NSUInteger kFlareSpriteTextureSlot = 1;
constexpr NSUInteger kFlareDirtTextureSlot = 2;

// The refraction effect's neutral perturbation: (127, 127, 0, 0) of 255 (the colour 0x00007F7F, 0xB605F0)
constexpr double kNeutralPerturbation = 127.0 / 255.0;

}  // namespace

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
    std::vector<f32> vertexFloats;
    std::vector<u32> indices;
    Gear::RandomTable& randomTable = Gear::randomTable();
    const f32 dirs[kScrollDirectionCount][2] = {{2, 0}, {-1, 2}, {-1, -2}};
    f32 walkU = 0;
    f32 walkV = 0;
    u32 scrollDirection = 0;

    auto addVertex = [&](f32 x, f32 y, f32 z, f32 patternU, f32 patternV) {
        vertexFloats.insert(vertexFloats.end(), {x, y, z, 0, 0, 0, walkU + patternU, walkV + patternV,
                                                 dirs[scrollDirection][0], dirs[scrollDirection][1]});
    };

    auto nextSlice = [&]() {
        scrollDirection = (scrollDirection + 1) % kScrollDirectionCount;
        walkU = (randomTable.next() * 2.0f - 1.0f) * kWalkStep + walkU;
        walkV = (randomTable.next() * 2.0f - 1.0f) * kWalkStep + walkV;
    };

    for (int plane = 0; plane < 2; plane++) {
        for (int i = 0; i < kPlaneSlices; i++) {
            const f32 position = f32(i) / kLastPlaneSlice * 2.0f - 1.0f;
            const u32 firstVertex = u32(vertexFloats.size() / kFloats);
            addVertex(0, 0, 0, 0.5f, 0.0f);
            if (plane == 0) {
                addVertex(position * 0.5f, 0.5f, -0.5f, kPlaneMiddleNearU, 0.5f);
                addVertex(position * 0.5f, 0.5f, 0.5f, kPlaneMiddleFarU, 0.5f);
                addVertex(position, 1, -1, kPlaneEndNearU, 1.0f);
                addVertex(position, 1, 1, kPlaneEndFarU, 1.0f);
            } else {
                addVertex(-0.5f, 0.5f, position * 0.5f, kPlaneMiddleNearU, 0.5f);
                addVertex(0.5f, 0.5f, position * 0.5f, kPlaneMiddleFarU, 0.5f);
                addVertex(-1, 1, position, kPlaneEndNearU, 1.0f);
                addVertex(1, 1, position, kPlaneEndFarU, 1.0f);
            }

            indices.insert(indices.end(),
                           {firstVertex, firstVertex + 1, firstVertex + 2, firstVertex + 1, firstVertex + 3,
                            firstVertex + 2, firstVertex + 2, firstVertex + 3, firstVertex + 4});
            nextSlice();
        }
    }

    for (int i = 0; i < kSquareSlices; i++) {
        const f32 size = f32(i + 1) * kSquareSpacing;
        const f32 half = size * 0.5f;
        const u32 firstVertex = u32(vertexFloats.size() / kFloats);

        addVertex(-size, size, -size, 0.5f - half, 0.5f - half);
        addVertex(size, size, -size, half + 0.5f, 0.5f - half);
        addVertex(-size, size, size, 0.5f - half, half + 0.5f);
        addVertex(size, size, size, half + 0.5f, half + 0.5f);
        indices.insert(indices.end(), {firstVertex, firstVertex + 1, firstVertex + 2, firstVertex + 2, firstVertex + 1,
                                       firstVertex + 3});
        nextSlice();
    }

    for (size_t triangle = 0; triangle < indices.size(); triangle += 3) {  // flat: one normal per slice
        Gear::Vec3 corners[kTriangleCorners];
        for (int k = 0; k < kTriangleCorners; k++) {
            corners[k] = {vertexFloats[indices[triangle + k] * kFloats],
                          vertexFloats[indices[triangle + k] * kFloats + 1],
                          vertexFloats[indices[triangle + k] * kFloats + 2]};
        }

        const Gear::Vec3 normal = Gear::normalize(Gear::cross(corners[1] - corners[0], corners[2] - corners[0]));
        for (int k = 0; k < kTriangleCorners; k++) {
            f32* vertexNormal = &vertexFloats[indices[triangle + k] * kFloats + 3];
            vertexNormal[0] = normal.x;
            vertexNormal[1] = normal.y;
            vertexNormal[2] = normal.z;
        }
    }

    shaftVertices = [device newBufferWithBytes:vertexFloats.data()
                                        length:vertexFloats.size() * sizeof(f32)
                                       options:MTLResourceStorageModeShared];
    shaftIndices = [device newBufferWithBytes:indices.data()
                                       length:indices.size() * sizeof(u32)
                                      options:MTLResourceStorageModeShared];
    shaftIndexCount = u32(indices.size());
}

// deviations.md #3: the dirt texture read as stored, blurred and made neutral where it's
// faint, once (cs_restore_lens_dirt); PS_LensFlare_Render stretches it.
id<MTLTexture> Renderer::Impl::restoredDirt(u32 texKey, LyN::K3D::Assets& assets) {
    if (auto found = restoredDirts.find(texKey); found != restoredDirts.end()) return found->second;
    id<MTLTexture> raw = rawTexture(texKey, assets);
    id<MTLTexture> restored = nil;
    if (raw) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                               width:raw.width
                                                              height:raw.height
                                                           mipmapped:NO];

        descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
        descriptor.storageMode = MTLStorageModePrivate;
        restored = [device newTextureWithDescriptor:descriptor];
        id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
        id<MTLComputeCommandEncoder> computeEncoder = [commandBuffer computeCommandEncoder];
        computeEncoder.label = @"lens dirt restore";
        [computeEncoder setComputePipelineState:dirtRestorePass];
        [computeEncoder setTexture:raw atIndex:0];
        [computeEncoder setTexture:restored atIndex:1];
        [computeEncoder setSamplerState:clampSampler atIndex:0];
        [computeEncoder dispatchThreads:MTLSizeMake(raw.width, raw.height, 1)
                  threadsPerThreadgroup:MTLSizeMake(kDirtRestoreGroupSize, kDirtRestoreGroupSize, 1)];
        [computeEncoder endEncoding];
        [commandBuffer commit];  // the queue runs it before any frame that samples it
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
    for (int i = 0; i < kCubeCorners; i++) {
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
    for (const LyN::K3D::SceneLensFlare& sceneFlare : scene.lensFlares) {
        flareSectors.push_back(sceneFlare.sectors);
        placedFlares[sceneFlare.objectKey].push_back(flares.size());
        GpuLensFlare placed;
        placed.flare = sceneFlare.flare;
        placed.objectKey = sceneFlare.objectKey;
        placed.lnsKey = sceneFlare.lnsKey;
        placed.registered = sceneFlare.registered;
        placed.intensity = sceneFlare.flare->intensity;
        placed.first = (sceneFlare.flare->flags & kFlareTakeFirstValueFlag) != 0;
        placeLensFlare(placed, sceneFlare.transform);
        for (const LyN::K3D::LensFlare::Element& element : sceneFlare.flare->elements) {
            placed.sprites.push_back(element.texture ? texture(element.texture, assets) : nil);
            id<MTLTexture> dirt = nil;
            if (element.dirt) {
                dirt = options.restoreLensDirt ? restoredDirt(element.dirt, assets) : texture(element.dirt, assets);
            }

            placed.dirts.push_back(dirt);
        }

        flares.push_back(std::move(placed));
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
void Renderer::Impl::encodeLensFlareQueries(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms) {
    if (flares.empty()) return;

    // A flare is an item of its object's sectors while its render instance is registered (0x63F550):
    // one the view doesn't collect isn't queried, eased or drawn, and keeps its visibility (+0x84)
    // until it's collected again. The collection tests the instance's bounding volume (0x47D820 ->
    // the box volume's vt+0x24, 0xB70D30): the .lns box under the instance's matrix, oriented.
    flareSeen.assign(flares.size(), 0);
    bool any = false;
    for (size_t flareIndex = 0; flareIndex < flares.size() && flareIndex < flareSectors.size(); flareIndex++) {
        const GpuLensFlare& placed = flares[flareIndex];
        bool seen = false;
        if (placed.registered && placed.flare && viewSees(placed.flare->viewports)) {
            const Gear::Vec3 boxMin{placed.flare->boxMin[0], placed.flare->boxMin[1], placed.flare->boxMin[2]};
            const Gear::Vec3 boxMax{placed.flare->boxMax[0], placed.flare->boxMax[1], placed.flare->boxMax[2]};
            seen = sectorView.acceptsOrientedBox(flareSectors[flareIndex], placed.world, boxMin, boxMax);
        }

        flareSeen[flareIndex] = seen;
        if (debug.logFlareVolumes && placed.registered && placed.flare &&
            viewSees(placed.flare->viewports)) {  // ZD_LOG_FLARE_VOLUMES
            const bool box = sectorView.acceptsBox(flareSectors[flareIndex], placed.boundsMin, placed.boundsMax);
            if (box != seen) {
                Gear::traceWrite(
                    Gear::Channel::FlareVolumes,
                    "flare %zu (%s, light at %.2f %.2f %.2f): the oriented volume %s it, the world box %s\n",
                    flareIndex, library ? library->nameOf(placed.objectKey).c_str() : "?", placed.position.x,
                    placed.position.y, placed.position.z, seen ? "keeps" : "drops", box ? "keeps" : "drops");
            }
        }

        any |= flareSeen[flareIndex] != 0;
    }

    id<MTLBlitCommandEncoder> blitEncoder = beginBlit(commandBuffer, "lens flare query reset");
    [blitEncoder fillBuffer:flareHits range:NSMakeRange(0, flareHits.length) value:0];
    [blitEncoder endEncoding];
    if (!any) return;

    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.depthAttachment.texture = depthRT;
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> queryEncoder = beginPass(commandBuffer, passDescriptor, "lens flare queries");
    [queryEncoder setRenderPipelineState:flareQueryPass];
    [queryEncoder setDepthStencilState:depthDecal];  // less-equal, no depth writes
    [queryEncoder setCullMode:MTLCullModeNone];  // 0xC13AC0: D3DRS_CULLMODE = D3DCULL_NONE
    [queryEncoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
    [queryEncoder setFragmentBuffer:flareHits offset:0 atIndex:kFlareHitsFragmentSlot];
    for (size_t flareIndex = 0; flareIndex < flares.size(); flareIndex++) {
        if (!flareSeen[flareIndex]) continue;
        FlareQueryUniforms query{};
        std::copy(&flares[flareIndex].cube[0][0], &flares[flareIndex].cube[0][0] + kCubeCornerFloats, &query.box[0][0]);
        query.flare = u32(flareIndex);
        [queryEncoder setVertexBytes:&query length:sizeof(query) atIndex:kDrawUniformsSlot];
        [queryEncoder setFragmentBytes:&query length:sizeof(query) atIndex:kDrawUniformsSlot];
        [queryEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kCubeVertexCount];
    }

    [queryEncoder endEncoding];
}

// 0xC13C60 for every flare the view collected (encodeLensFlareQueries), into the half-size lens
// flare buffer. Returns false when nothing was drawn.
bool Renderer::Impl::encodeLensFlares(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                      const Gear::Mat4& viewProjection, const Camera& camera, u32 width, u32 height) {
    if (flares.empty() || flareSeen.size() != flares.size()) return false;
    const f32 screenAspect = f32(width) / f32(std::max(height, 1u));
    const f32 tanHalfFov = std::tan(camera.fovY * 0.5f);
    const Gear::Vec3 forward = camera.forward();
    const std::vector<u8>& seen = flareSeen;

    // Each flare's visibility: the query result times the distance fades, eased over
    // frames by the smoothing factor (0xC13C60), or taken at once the first time a flare with
    // flag 0x40 is drawn. It stays on the GPU.
    id<MTLComputeCommandEncoder> visibilityEncoder = beginCompute(commandBuffer, "lens flare visibility");
    [visibilityEncoder setComputePipelineState:flareVisibilityPass];
    [visibilityEncoder setBuffer:flareVisibility offset:0 atIndex:kFlareVisibilitySlot];
    [visibilityEncoder setBuffer:flareHits offset:0 atIndex:kFlareHitsComputeSlot];
    for (size_t flareIndex = 0; flareIndex < flares.size(); flareIndex++) {
        if (!seen[flareIndex]) continue;
        const LyN::K3D::LensFlare& lensFlare = *flares[flareIndex].flare;
        const f32 cameraDistance = Gear::length(camera.position - flares[flareIndex].position);
        f32 fade = 1;

        if (lensFlare.flags & kFlareFadeInFlag) {
            fade = std::clamp((cameraDistance - lensFlare.fadeIn[0]) / (lensFlare.fadeIn[1] - lensFlare.fadeIn[0]),
                              0.0f, 1.0f);
        }

        if (lensFlare.flags & kFlareFadeOutFlag) {
            fade *=
                1 - std::clamp((cameraDistance - lensFlare.fadeOut[0]) / (lensFlare.fadeOut[1] - lensFlare.fadeOut[0]),
                               0.0f, 1.0f);
        }

        FlareVisibilityUniforms visibility{};
        visibility.fade = fade;
        visibility.smoothing = lensFlare.smoothing;
        visibility.intensity = flares[flareIndex].intensity;
        visibility.first = flares[flareIndex].first ? 1 : 0;
        flares[flareIndex].first = false;
        visibility.flare = u32(flareIndex);
        [visibilityEncoder setBytes:&visibility length:sizeof(visibility) atIndex:kDrawUniformsSlot];
        [visibilityEncoder dispatchThreads:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    }

    [visibilityEncoder endEncoding];

    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = lensRT;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "lens flares");

    // (every set of the pass's pipeline, vertex slot 3, sampler 0 and textures goes through the encoder's
    // state cache: a flare's sprite or dirt texture that the last element bound isn't bound again)
    EncoderState& state = EncoderState::of(encoder);
    state.pipeline(flarePass);
    state.vertexBuffer(flareVisibility, 0,
                       kFlareVisibilitySlot);  // the flares' visibility, which the vertex shader reads
    state.fragmentSampler(clampSampler, 0);
    int drawn = 0;
    for (size_t flareIndex = 0; flareIndex < flares.size(); flareIndex++) {
        if (!seen[flareIndex]) continue;
        const GpuLensFlare& placed = flares[flareIndex];
        const LyN::K3D::LensFlare& lensFlare = *placed.flare;
        const Gear::Vec3 position = placed.position;
        const f32 clip[4] = {viewProjection.at(0, 0) * position.x + viewProjection.at(0, 1) * position.y +
                                 viewProjection.at(0, 2) * position.z + viewProjection.at(0, 3),
                             viewProjection.at(1, 0) * position.x + viewProjection.at(1, 1) * position.y +
                                 viewProjection.at(1, 2) * position.z + viewProjection.at(1, 3),
                             0,
                             viewProjection.at(3, 0) * position.x + viewProjection.at(3, 1) * position.y +
                                 viewProjection.at(3, 2) * position.z + viewProjection.at(3, 3)};

        if (clip[3] <= 1e-4f) continue;
        const f32 lightX = clip[0] / clip[3] * 0.5f + 0.5f;
        const f32 lightY = clip[1] / clip[3] * 0.5f + 0.5f;
        const f32 centreOffsetX = 0.5f - lightX;
        const f32 centreOffsetY = 0.5f - lightY;
        const f32 dist =
            std::sqrt(centreOffsetX * centreOffsetX + centreOffsetY * centreOffsetY);  // from the screen centre
        const bool inFront = Gear::dot(position - camera.position, forward) > 0;

        for (size_t i = 0; i < lensFlare.elements.size(); i++) {
            const LyN::K3D::LensFlare::Element& element = lensFlare.elements[i];
            if (!placed.sprites[i]) continue;
            auto lerpBy = [&](const f32 range[2], u32 flag) {
                return (element.flags & flag) ? (1 - dist) * range[0] + range[1] * dist : range[0];
            };

            f32 size = lerpBy(element.size, kElementSizeByDistanceFlag);
            const f32 alpha = lerpBy(element.alpha, kElementAlphaByDistanceFlag);
            const f32 aspect = lerpBy(element.aspect, kElementAspectByDistanceFlag);
            const f32 elementX = element.position * centreOffsetX + 0.5f;
            const f32 elementY = element.position * centreOffsetY + 0.5f;

            if (element.flags & kElementWorldSizeFlag) size /= clip[3] * tanHalfFov;
            f32 angle = element.rotation * kRadiansPerDegree;
            bool flip = false;
            if (element.flags & kElementFaceLightFlag) {  // turned to face the light
                const f32 dx = 0.5f - elementX;
                const f32 dy = 0.5f - elementY;
                const f32 r = std::sqrt(dx * dx + dy * dy);
                f32 faceAngle = r > 0 ? std::acos(std::clamp(std::fabs(dx) / r, 0.0f, 1.0f)) : 0.0f;

                if (elementX < 0.5f) {
                    faceAngle = -faceAngle;
                    flip = true;
                }

                if (elementY < 0.5f) faceAngle = -faceAngle;
                angle += faceAngle;
            }

            const f32 edge = inFront ? std::clamp(element.edgeFade * (1 - dist * kSquareRootOfTwo), 0.0f, 1.0f) : 0.0f;

            // The original skips elements whose alpha (with the visibility) is under 1/255;
            // the visibility is applied on the GPU here.
            const f32 elementAlpha = alpha * edge;
            if (elementAlpha < kMinElementAlpha) continue;
            FlareElementUniforms uniforms{};
            uniforms.centerHalf[0] = elementX;
            uniforms.centerHalf[1] = elementY;
            uniforms.centerHalf[2] = size * aspect * 0.5f;
            uniforms.centerHalf[3] = size * 0.5f;
            uniforms.rotation[0] = std::cos(angle);
            uniforms.rotation[1] = std::sin(angle);
            uniforms.rotation[2] = flip ? 1.0f : 0.0f;
            uniforms.rotation[3] = screenAspect;

            // 0.25 because the lens buffer is merged in packed RGB10A2 units like the bloom
            const f32 colourScale = element.intensity * kLensBufferScale / kColourByteRange;
            uniforms.color[0] = f32(element.color & kColourByteMask) * colourScale;
            uniforms.color[1] = f32((element.color >> kGreenShift) & kColourByteMask) * colourScale;
            uniforms.color[2] = f32((element.color >> kBlueShift) & kColourByteMask) * colourScale;
            uniforms.color[3] = elementAlpha;
            if (placed.dirts[i]) {
                uniforms.dirt[0] = 1;
                uniforms.dirt[1] = options.restoreLensDirt ? 1.0f : 0.0f;
                uniforms.dirt[2] = kLensDirtRestore * options.lensDirtStrength;
            }

            uniforms.flare = u32(flareIndex);
            [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
            [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
            state.fragmentTexture(placed.sprites[i], kFlareSpriteTextureSlot);
            state.fragmentTexture(placed.dirts[i] ? placed.dirts[i] : white, kFlareDirtTextureSlot);
            [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
            drawn++;
        }
    }

    [encoder endEncoding];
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
bool Renderer::Impl::encodeRefraction(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                      const Frustum& frustum, const std::vector<DrawItem>& meshItems,
                                      const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                                      FrameStats& stats) {
    std::vector<const DrawItem*> items;
    const std::vector<DrawItem>* lists[] = {&refractionItems, &meshItems};
    for (const std::vector<DrawItem>* list : lists) {
        for (const DrawItem& draw : *list) {
            if (visible(frustum, draw)) items.push_back(&draw);
        }
    }

    const bool particles = !particleDraws.empty() && !debug.noParticles;
    if (items.empty() && !particles) return false;

    // The post chain reads the G-buffer's depth (GBufferZRead), which these writes don't reach
    if (postDepth == depthRT) {
        id<MTLBlitCommandEncoder> blitEncoder = beginBlit(commandBuffer, "refraction: opaque depth copy");
        [blitEncoder copyFromTexture:depthRT toTexture:sceneDepthRT];
        [blitEncoder endEncoding];
        postDepth = sceneDepthRT;
    }

    MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    passDescriptor.colorAttachments[0].texture = perturbationRT;
    passDescriptor.colorAttachments[0].loadAction = MTLLoadActionClear;
    passDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(kNeutralPerturbation, kNeutralPerturbation, 0, 0);
    passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    passDescriptor.depthAttachment.texture = depthRT;
    passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
    passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, passDescriptor, "refraction perturbation");
    [encoder setDepthStencilState:depthLessEqualWrite];
    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
    [encoder setFragmentSamplerState:sampler atIndex:0];

    // VS_UVConst (0x4D4020, the UV clock), VS_RefElement (0x4F4FD0, once a frame), PS_RefElement
    auto bind = [&](const RefractionMaterial& material, const f32 model[16], bool vertexColours) {
        RefractionUniforms uniforms{};
        std::copy(model, model + 16, uniforms.model);
        worldViewProj(model, uniforms.modelViewProj);
        for (int k = 0; k < 2; k++) {
            f32 rows[8];
            LyN::K3D::uvMatrix(material.uv[k], uvClock, rows);
            std::copy(rows, rows + 4, uniforms.uvMat[2 * k]);
            std::copy(rows + 4, rows + 8, uniforms.uvMat[2 * k + 1]);
        }

        if (material.features & Refr::kAnimatedTexture) {
            uniforms.atlas[0] = material.columns;
            uniforms.atlas[1] = 1.0f / material.columns;
            uniforms.atlas[3] = material.speed * globalTime;
        }

        uniforms.bumpParams[0] = material.intensity;
        uniforms.features[0] = material.features;
        uniforms.features[1] = vertexColours ? 1 : 0;  // USE_RLI1
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
        [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
        [encoder setFragmentTexture:material.bump atIndex:0];
        [encoder setFragmentTexture:material.mask atIndex:1];
    };

    if (!items.empty()) {
        [encoder setRenderPipelineState:refractionPass];
        for (const DrawItem* draw : items) {
            bind(*draw->material->refraction, draw->uniforms.model, (draw->uniforms.features2[0] & 1) != 0);
            drawIndexed(encoder, *draw, stats);
        }
    }

    if (particles) {  // world-space quads with vertex colours
        [encoder setRenderPipelineState:refractionParticlePass];
        const Gear::Mat4 identity = Gear::Mat4::identity();
        for (const ParticleDraw& particleDraw : particleDraws) {
            bind(*particleDraw.material->refraction, identity.m, true);
            drawParticles(encoder, particleDraw, particleVertices, stats);
        }
    }

    [encoder endEncoding];
    return true;
}

}  // namespace Host::Render
