// Projectors (source): the two ways the renderer projects a texture onto the world.
//   The Projector material layer (setupProjector, drawProjector): K3D_material_Projector, a run-time item's layer with
//   projections, drawn in the forward pass with the transparent list.
//   The texture projectors (setupTextureProjection, setTextureProjectors, encodeTextureProjection): boxes painted into
//   the G-buffer's albedo and light parameters through a stencil volume, after the opaque draws and before the lights.
// Was: projector_material.mm, texture_projection.mm. Specified by docs/formats/material.md (Projector) and
// docs/gameplay/gore.md (7.2 and 6.3); the sources of the numbers are the addresses in the comments below.

#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

namespace {

// The Projector layer: blend states 0x25..0x28 are the forward blend modes 1..4 (the state minus 0x24)
constexpr u32 kProjectorBlendStateFirst = 0x25;
constexpr u32 kProjectorBlendStateLast = 0x28;
constexpr u32 kProjectorBlendStateBase = 0x24;

// A projector layer draws at most four projections (USE_PROJ2..4), each with three rows of its world-to-texture matrix
constexpr u32 kProjectionSlotCount = 4;
constexpr int kProjectionMatrixRows = 3;

// A 4x4 matrix's floats, and the UV mapper's two rows of four
constexpr int kMatrixFloats = 16;
constexpr int kUvMatrixFloats = 8;

// 0x4CF530 and the draw setup: the forward lights' indices a draw takes
constexpr int kForwardLightIndexCount = 12;

// The depth fade's fraction is clamped to 0.01..1 (the projector layer's c5, c6 and the texture projector's alpha).
// (std::min and std::clamp take these constants as f32(...) / u32(...) copies: a reference to the constant itself
// changes the compiled code)
constexpr f32 kMinFadeFraction = 0.01f;

// The projector layer's fragment textures: 0..3 the projections' textures, then the diffuse and the normal map
constexpr NSUInteger kProjectorDiffuseSlot = 4;
constexpr NSUInteger kProjectorNormalSlot = 5;

// core/textureProjection.hlsl's TextureProjectionUniforms
struct TextureProjectionUniforms {
    f32 worldToTexture[16];
    f32 rect[4];
    f32 alphaParams[4];
    f32 projDirection[4];
    f32 lightParam[4];
};

// The renderer's box mesh (+0x2F48, made by 0x484FB0 -> 0x4CE130(2.0)): the corners of a cube of
// side 2 about the origin, vertex c * 4 + b * 2 + a at ((a, c, b) - 0.5) * 2, and its 12
// triangles (DAT_00D30428)
constexpr u32 kBoxCornerCount = 8;
constexpr NSUInteger kBoxIndexCount = 36;
constexpr f32 kBoxCorners[kBoxCornerCount][3] = {{-1, -1, -1}, {1, -1, -1}, {-1, -1, 1}, {1, -1, 1},
                                                 {-1, 1, -1},  {1, 1, -1},  {-1, 1, 1},  {1, 1, 1}};
constexpr u16 kBoxTriangles[kBoxIndexCount] = {0, 2, 3, 3, 1, 0, 4, 5, 7, 7, 6, 4, 0, 1, 5, 5, 4, 0,
                                               1, 3, 7, 7, 5, 1, 3, 2, 6, 6, 7, 3, 2, 0, 4, 4, 6, 2};

// The stencil buffer's bits in the texture projectors' pass: the G-buffer marks the surfaces that take a projection
// with bit 0x80 (DrawItem::stencil); the stencil volume sets bit 0x02 where a surface lies inside the projector's box
constexpr u8 kStencilGBufferMarked = 0x80;
constexpr u8 kStencilInsideVolume = 0x02;
constexpr u8 kStencilVolumeReadMask = 0x01;
constexpr u8 kStencilNone = 0x00;

// The stencil reference values of the three draws: the rectangle clears bit 0x02 (0), the box sets it (3), the
// projection reads both bits (0x82)
constexpr u32 kStencilReferenceClear = 0;
constexpr u32 kStencilReferenceVolume = 3;
constexpr u32 kStencilReferenceProjection = 0x82;

// The stencil volume's vertex constants slot (the screen rectangle, then the box's world-view-projection)
constexpr NSUInteger kStencilVertexBytesSlot = 3;

// The box is drawn 5 per cent bigger than the projector's extents (0x5230C0)
constexpr f32 kStencilBoxScale = 1.05f;

// The light parameters' second value is per cent
constexpr f32 kPercentToFraction = 0.01f;

// 0x522D80: the box's screen rectangle, left, top, right, bottom in 0..1 (the top left the
// origin): its eight corners through the view's projection, the whole screen when one is behind
// the camera (clip z < 0). The clamps are the exe's, the bottom's included.
void screenRect(const LyN::K3D::TextureProjector& projector, const Gear::Mat4& viewProjection, f32 rect[4]) {
    const Gear::Vec3 axisX{projector.matrix.m[0], projector.matrix.m[1], projector.matrix.m[2]};
    const Gear::Vec3 axisY{projector.matrix.m[4], projector.matrix.m[5], projector.matrix.m[6]};
    const Gear::Vec3 axisZ{projector.matrix.m[8], projector.matrix.m[9], projector.matrix.m[10]};
    const Gear::Vec3 origin{projector.matrix.m[12], projector.matrix.m[13], projector.matrix.m[14]};
    f32 minX = 1, maxX = -1, minY = 1, maxY = -1;

    for (u32 i = 0; i < kBoxCornerCount; i++) {
        const f32 localX = (i & 4) ? projector.halfWidth : -projector.halfWidth;
        const f32 localY = (i & 2) ? projector.halfHeight : -projector.halfHeight;
        const f32 localZ = (i & 1) ? projector.farPlane : projector.nearPlane;
        const Gear::Vec3 corner{axisX.x * localX + axisY.x * localY + axisZ.x * localZ + origin.x,
                                axisX.y * localX + axisY.y * localY + axisZ.y * localZ + origin.y,
                                axisX.z * localX + axisY.z * localY + axisZ.z * localZ + origin.z};

        const auto clip = [&](int row) {
            return viewProjection.at(row, 0) * corner.x + viewProjection.at(row, 1) * corner.y +
                   viewProjection.at(row, 2) * corner.z + viewProjection.at(row, 3);
        };

        if (clip(2) < 0.0f) {
            rect[0] = 0, rect[1] = 0, rect[2] = 1, rect[3] = 1;
            return;
        }

        const f32 inv = 1.0f / clip(3);
        const f32 sx = inv * clip(0), sy = inv * clip(1);
        if (maxX < sx) {
            maxX = sx;
            if (1.0f - sx < 0.0f) maxX = 1.0f;
        }

        if (sx < minX) {
            minX = sx;
            if (sx - -1.0f < 0.0f) minX = -1.0f;
        }

        if (maxY < sy) {
            maxY = sy;
            if (1.0f - sy < 0.0f) maxY = 1.0f;
        }

        if (sy < minY) {
            minY = -1.0f;
            if (0.0f <= sy - -1.0f) minY = sy;
        }
    }

    rect[0] = (minX + 1.0f) * 0.5f;
    if (0.0f <= -rect[0]) rect[0] = 0.0f;
    rect[1] = 0.5f - maxY * 0.5f;
    if (0.0f <= -rect[1]) rect[1] = 0.0f;
    rect[2] = (maxX + 1.0f) * 0.5f;
    if (0.0f <= rect[2] - 1.0f) rect[2] = 1.0f;
    const f32 bottom = 0.5f - minY * 0.5f;
    rect[3] = bottom - 1.0f < 0.0f ? bottom : 1.0f;
}

// A depth-stencil state of 0x4ABA00's table, as 0x5BD6D0 turns it into D3D's: the depth test
// (no writes in these), the stencil the same on both faces (TWOSIDEDSTENCIL off)
id<MTLDepthStencilState> stencilState(id<MTLDevice> device, MTLCompareFunction depth, MTLCompareFunction func,
                                      MTLStencilOperation pass, MTLStencilOperation depthFail, u8 readMask,
                                      u8 writeMask) {
    MTLDepthStencilDescriptor* descriptor = [MTLDepthStencilDescriptor new];
    descriptor.depthCompareFunction = depth;
    descriptor.depthWriteEnabled = NO;
    MTLStencilDescriptor* stencil = [MTLStencilDescriptor new];
    stencil.stencilCompareFunction = func;
    stencil.stencilFailureOperation = MTLStencilOperationKeep;
    stencil.depthFailureOperation = depthFail;
    stencil.depthStencilPassOperation = pass;
    stencil.readMask = readMask;
    stencil.writeMask = writeMask;
    descriptor.frontFaceStencil = stencil;
    descriptor.backFaceStencil = stencil;

    return [device newDepthStencilStateWithDescriptor:descriptor];
}

}  // namespace

// K3D_material_Projector's draw (shaders/material/ProjectorMaterial.hlsl): a run-time item's Projector
// layer with projections (a material animation instance's, K3D/MaterialAnimation/MaterialAnimationProjector.h), drawn in the
// forward pass with the transparent list (its pass mask, 0x4FE890: 0x808088, 0x20808088 lit, with a
// projection or FORCE_PROJECTION, else nothing), never into the spot shadow maps (vt+0x2C 0x54A8B0
// excludes pass 2). docs/formats/material.md, Projector; docs/gameplay/gore.md 7.2.
// The draw setup 0x4FDDB0's defines and textures: the diffuse (slot 0, +0x54) when it has a texture and
// is enabled (USE_DIFFUSE), else Internal/White; the normal map (slot 1, +0x70) when it has a texture, is
// enabled and the layer is lit (flags 0x30: USE_BUMP_TEXTURE, USE_NORMALMAP_BC5 for a BC5 map, format
// byte 0x20), else the default; USE_UV_TRANSFORM when the UV mapper transforms (0x5A5190); the flags'
// defines (DIST_FADE 1, ANGULAR_FADE 2, FORCE_PROJECTION 4, ALPHATEST 8, DIFFUSE_LIGHTING 0x10,
// SPECULAR_LIGHTING 0x20; without 0x40 BOX_ENV0/1 masked out); the blend state +0x3E0 (0x4AB7F0).
void Renderer::Impl::setupProjector(GpuMaterial& gpuMaterial, const LyN::K3D::MaterialLayer& layer,
                                    LyN::K3D::Assets& assets) {
    auto projectorMaterial = std::make_shared<ProjectorMaterial>();
    ProjectorMaterial& material = *projectorMaterial;
    material.p = layer.projector;
    namespace ProjectorFlag = LyN::K3D::ProjectorFlags;
    const u32 flags = material.p.flags;
    u32& features = material.features;

    if (flags & ProjectorFlag::kDistFade) features |= Proj::kDistFade;
    if (flags & ProjectorFlag::kAngularFade) features |= Proj::kAngularFade;
    if (flags & ProjectorFlag::kForce) features |= Proj::kForce;
    if (flags & ProjectorFlag::kAlphaTest) features |= Proj::kAlphaTest;
    if (flags & ProjectorFlag::kDiffuseLighting) features |= Proj::kDiffuseLighting;
    if (flags & ProjectorFlag::kSpecularLighting) features |= Proj::kSpecularLighting;
    material.diffuse = material.normal = white;
    if (u32 key = layer.slotKey(0)) {
        if (id<MTLTexture> diffuseTexture = texture(key, assets)) {
            material.diffuse = diffuseTexture;
            features |= Proj::kDiffuse;
        }
    }

    if (u32 key = layer.slotKey(1);
        key && (flags & (ProjectorFlag::kDiffuseLighting | ProjectorFlag::kSpecularLighting))) {
        if (auto normalAsset = assets.texture(key)) {
            if (id<MTLTexture> normalTexture = texture(key, assets)) {
                material.normal = normalTexture;
                features |= Proj::kBump;
                if (normalAsset->data.format == LyN::K3D::PixelFormat::BC5) features |= Proj::kBc5;
            }
        }
    }

    if (material.p.uv.transforms()) features |= Proj::kUvTransform;

    // [I] A planar mapper's projection isn't made here (none of the two shipped layers' is planar)
    // Blend states 0x25..0x28: the forward blend modes 1..4 (alpha, premultiplied, additive, One/One);
    // [I] another state (none shipped) draws as 0x25
    if (material.p.blendState >= kProjectorBlendStateFirst && material.p.blendState <= kProjectorBlendStateLast) {
        material.blend = material.p.blendState - kProjectorBlendStateBase;
    } else {
        material.blend = 1;
    }

    std::copy(layer.slotParams[0].color, layer.slotParams[0].color + 4, material.diffuseColor);  // PS c9 (+0x5C)
    gpuMaterial.projector = projectorMaterial;
    gpuMaterial.alpha = LyN::K3D::AlphaMode::Blend;
}

// 0x4FE8D0's constants (VS c17..c32) and the draw setup's (PS c5..c10, the samplers), then the part
// drawn as the forward pass's other run-time items (encodeForward: its depth range and skinning).
void Renderer::Impl::drawProjector(id<MTLRenderCommandEncoder> encoder, const DrawItem& item, const Camera& camera,
                                   FrameStats& stats) {
    const ProjectorMaterial& material = *item.material->projector;
    const LyN::K3D::MatAnimProjectorDraw* projections = item.matAnim ? item.matAnim->projector.get() : nullptr;
    if (!projections || projections->count == 0) return;  // (FORCE_PROJECTION: the loader clears it)
    const u32 count = std::min<u32>(projections->count, u32(kProjectionSlotCount));
    ProjUniforms uniforms{};
    std::copy(item.uniforms.model, item.uniforms.model + kMatrixFloats, uniforms.model);
    worldViewProj(item.uniforms.model, uniforms.modelViewProj);
    for (u32 k = 0; k < count; k++) {
        const LyN::K3D::MatAnimProjectorDraw::Slot& slot = projections->slots[k];
        for (int row = 0; row < kProjectionMatrixRows; row++)
            std::copy(slot.worldToTexture[row], slot.worldToTexture[row] + 4,
                      uniforms.worldToTexture[kProjectionMatrixRows * k + row]);
        std::copy(slot.direction, slot.direction + 4, uniforms.projDirection[k]);
    }

    f32 rows[kUvMatrixFloats];
    LyN::K3D::uvMatrix(material.p.uv, uvClock, rows);
    std::copy(rows, rows + kUvMatrixFloats, &uniforms.uvMat[0][0]);

    // c5, c6: per slot (1 / f) × −1 and 1 / f, f its depth-fade fraction clamped to 0.01..1 (an unused
    // slot's, zero, as 0.01); c7: the slots' fades
    for (u32 k = 0; k < kProjectionSlotCount; k++) {
        const f32 fraction = k < count ? projections->slots[k].distFadeFraction : 0.0f;
        f32 clamped = fraction - kMinFadeFraction >= 0.0f ? fraction : kMinFadeFraction;
        if (1.0f - fraction < 0.0f) clamped = 1.0f;
        const f32 inv = 1.0f / clamped;
        f32* fade = k < 2 ? uniforms.distFade12 : uniforms.distFade34;
        fade[2 * (k & 1)] = inv * -1.0f;
        fade[2 * (k & 1) + 1] = inv;
        uniforms.globalFade[k] = k < count ? projections->slots[k].fade : 0.0f;
    }

    uniforms.thresholdSelfIllum[0] = material.p.threshold;  // c8: +0x8C, +0x3F4, 0, 0
    uniforms.thresholdSelfIllum[1] = material.p.selfIllum;
    std::copy(material.diffuseColor, material.diffuseColor + 4, uniforms.diffuseColor);
    uniforms.specParam[0] = material.p.specIntensity;  // c10: +0x3E4, +0x3E8, +0x3F0, +0x3EC
    uniforms.specParam[1] = material.p.specPower;
    uniforms.specParam[2] = material.p.envBlur;
    uniforms.specParam[3] = material.p.envIntensity;

    // ps_GlobalLighting.mViewI (0x4CF530, c28..c30): the view's axes in the world, the camera's matrix
    // (0x4B5B40: X, −Z, Y) through the context's +0xE0 / +0x120 (0x482F90)
    const Gear::Vec3 forward = camera.forward();
    const Gear::Vec3 right = camera.right();
    const Gear::Vec3 up = Gear::cross(right, forward);
    const Gear::Vec3 axes[3] = {right, up * -1.0f, forward};

    for (int i = 0; i < 3; i++) {
        uniforms.viewI[i][0] = axes[i].x;
        uniforms.viewI[i][1] = axes[i].y;
        uniforms.viewI[i][2] = axes[i].z;
    }

    std::copy(item.uniforms.sh, item.uniforms.sh + kMatrixFloats, &uniforms.sh[0][0]);
    for (int i = 0; i < kMatrixFloats; i++) (&uniforms.sh[0][0])[i] *= precompFactor(item);  // 0x5AF630
    uniforms.features[0] = material.features;
    uniforms.features[1] = item.uniforms.params[0] > 0 ? 1 : 0;  // USE_SH
    uniforms.features[2] = count;  // USE_PROJ2..4
    if (material.features & (Proj::kDiffuseLighting | Proj::kSpecularLighting)) {
        // The lit forward pass (pass mask 0x20000000): the draw's forward lights
        const ForwardLights lights = pickForwardLightsFor(item);
        std::copy(lights.index, lights.index + kForwardLightIndexCount, uniforms.lights);
        uniforms.lightCounts[0] = lights.omni;
        uniforms.lightCounts[1] = lights.spot;
    }

    [encoder setRenderPipelineState:item.palette ? projForwardSkinned[material.blend] : projForward[material.blend]];
    [encoder setDepthStencilState:depthDecal];  // the list's default: LESSEQUAL, no depth writes
    [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:2];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:2];

    // Samplers 0..3 the projections' textures with the manager's +0x141C (clamped, bilinear: the
    // forward pass's sampler 1), or Internal/White; 4 the diffuse, 5 the normal map
    for (u32 k = 0; k < kProjectionSlotCount; k++) {
        id<MTLTexture> projectionTexture = nil;
        if (k < count && projections->slots[k].texture)
            projectionTexture = texture(projections->slots[k].texture, *assets);
        [encoder setFragmentTexture:projectionTexture ? projectionTexture : white atIndex:k];
    }

    [encoder setFragmentTexture:material.diffuse atIndex:kProjectorDiffuseSlot];
    [encoder setFragmentTexture:material.normal atIndex:kProjectorNormalSlot];
    if (item.maxZ < 1.0f)
        [encoder setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, double(item.maxZ)}];
    if (item.palette) {
        [encoder setVertexBuffer:item.mesh->blend
                          offset:0
                         atIndex:kSkinBlendSlot];  // include/OpGeom.hlsli kSkinBlendBuffer
        [encoder setVertexBuffer:item.palette offset:0 atIndex:kSkinPaletteSlot];  // kSkinPaletteBuffer
    }

    drawIndexed(encoder, item, stats);
    if (item.maxZ < 1.0f) [encoder setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, 1}];
}

// The texture projectors' pass (0x4BD490, the renderer's +0x2F1C): each projector the view keeps
// painted into the G-buffer's albedo and light parameters with core/textureProjection.fx's
// tech_TextureProjection_Deferred, after the opaque draws and the CrackDirt decals and before the
// lights (the G-buffer step 0x47FAF0), through a stencil volume: only the surfaces the G-buffer
// marked (bit 0x80, DrawItem::stencil) inside the projector's box take it. docs/gameplay/gore.md
// 6.3; the [I]s: docs/deviations.md T43.
void Renderer::Impl::setupTextureProjection() {
    // The shader (0x4BDB50) and the blend (0x4BDAC0): SrcAlpha / InvSrcAlpha, write mask 0x777 (RGB
    // only), into RT0 = the albedo and RT1 = the light parameters (0x4BD580)
    MTLRenderPipelineDescriptor* projectionDescriptor = [MTLRenderPipelineDescriptor new];
    projectionDescriptor.vertexFunction = fn("core/textureProjection", "VS_TextureProjection");
    projectionDescriptor.fragmentFunction = fn("core/textureProjection", "PS_TextureProjection_Deferred");
    const MTLPixelFormat formats[2] = {kAlbedoFormat, kLightParamsFormat};
    for (int i = 0; i < 2; i++) {
        auto* attachment = projectionDescriptor.colorAttachments[i];
        attachment.pixelFormat = formats[i];
        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        attachment.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    }

    projectionDescriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
    projectionDescriptor.stencilAttachmentPixelFormat = kStencilFormat;
    NSError* error = nil;
    textureProjectionPass = [device newRenderPipelineStateWithDescriptor:projectionDescriptor error:&error];
    if (!textureProjectionPass)
        throw Gear::LoadError(std::string("texture projection pipeline: ") + error.localizedDescription.UTF8String);

    // The stencil volume's draws: core/utils.fx's tech_QuadStencil and tech_GeomStencil (renderer
    // +0x1388, +0x1389; 0x4829D0) with blend state 0x14 (no colour writes)
    for (int variant = 0; variant < 2; variant++) {
        MTLRenderPipelineDescriptor* stencilDescriptor = [MTLRenderPipelineDescriptor new];
        stencilDescriptor.vertexFunction =
            fn("core/utils", variant == 0 ? "vs_Main_QuadStencil" : "vs_Main_GeomStencil");
        stencilDescriptor.fragmentFunction = fn("core/utils", "ps_Main_Null");
        for (int i = 0; i < 2; i++) {
            stencilDescriptor.colorAttachments[i].pixelFormat = formats[i];
            stencilDescriptor.colorAttachments[i].writeMask = MTLColorWriteMaskNone;
        }

        stencilDescriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
        stencilDescriptor.stencilAttachmentPixelFormat = kStencilFormat;
        id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:stencilDescriptor
                                                                                     error:&error];
        if (!pipeline)
            throw Gear::LoadError(std::string("stencil volume pipeline: ") + error.localizedDescription.UTF8String);
        (variant == 0 ? quadStencilPass : geomStencilPass) = pipeline;
    }

    // Depth-stencil state (0, 6) (0x518E00): depth ALWAYS; stencil ALWAYS, REPLACE with 0 into bit
    // 0x02. (1, 7) (0x518EC0): depth LESSEQUAL; stencil ALWAYS, INVERT bit 0x02 where the depth test
    // fails, read mask 0x01. (0, 5) (0x519000): depth ALWAYS; stencil EQUAL to 0x82 under read mask
    // 0x82, ZERO on pass under write mask 0x02 when the device's +0x6C7C bit 3 is set (0x5A2D00),
    // which nothing sets (0x59FDF0 clears it): write mask 0.
    stencilClearVolume =
        stencilState(device, MTLCompareFunctionAlways, MTLCompareFunctionAlways, MTLStencilOperationReplace,
                     MTLStencilOperationKeep, kStencilNone, kStencilInsideVolume);
    stencilVolume = stencilState(device, MTLCompareFunctionLessEqual, MTLCompareFunctionAlways, MTLStencilOperationKeep,
                                 MTLStencilOperationInvert, kStencilVolumeReadMask, kStencilInsideVolume);
    stencilProjection =
        stencilState(device, MTLCompareFunctionAlways, MTLCompareFunctionEqual, MTLStencilOperationZero,
                     MTLStencilOperationKeep, kStencilGBufferMarked | kStencilInsideVolume, kStencilNone);
    boxMeshVertices = [device newBufferWithBytes:kBoxCorners
                                          length:sizeof(kBoxCorners)
                                         options:MTLResourceStorageModeShared];
    boxMeshIndices = [device newBufferWithBytes:kBoxTriangles
                                         length:sizeof(kBoxTriangles)
                                        options:MTLResourceStorageModeShared];

    // Sampler state 8: bilinear, address 4 (D3DTADDRESS_BORDER). [I] Its border colour (taken as the
    // default 0, transparent black) and its mip filter (none: the base level)
    MTLSamplerDescriptor* samplerDescriptor = [MTLSamplerDescriptor new];
    samplerDescriptor.minFilter = MTLSamplerMinMagFilterLinear;
    samplerDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
    samplerDescriptor.mipFilter = MTLSamplerMipFilterNotMipmapped;
    samplerDescriptor.sAddressMode = MTLSamplerAddressModeClampToBorderColor;
    samplerDescriptor.tAddressMode = MTLSamplerAddressModeClampToBorderColor;
    samplerDescriptor.borderColor = MTLSamplerBorderColorTransparentBlack;
    textureProjectionSampler = [device newSamplerStateWithDescriptor:samplerDescriptor];
}

void Renderer::Impl::setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors) {
    textureProjectors = projectors;
}

void Renderer::Impl::encodeTextureProjection(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                             const Gear::Mat4& viewProjection, FrameStats& stats) {
    // The view's projectors: those of the sectors it reaches whose box is inside the volumes it
    // reaches them through (0x47D820), collected into its list (0x4A93C0). [I] The box tested as its
    // world bounds, the list in the projectors' id order
    std::vector<const LyN::K3D::TextureProjector*> kept;
    for (const LyN::K3D::TextureProjector& projector : textureProjectors) {
        const LyN::K3D::WorldBox box = projector.worldBox();
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits against the masks
        if (!sectorView.acceptsBox(projector.sectors, box.center - box.half, box.center + box.half)) continue;
        if (!assets || !texture(projector.texture, *assets)) continue;
        kept.push_back(&projector);
    }

    if (kept.empty()) return;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    id<MTLTexture> targets[2] = {albedoRT, lightParamsRT};
    for (int i = 0; i < 2; i++) {
        pass.colorAttachments[i].texture = targets[i];
        pass.colorAttachments[i].loadAction = MTLLoadActionLoad;
        pass.colorAttachments[i].storeAction = MTLStoreActionStore;
    }

    // The G-buffer's depth (as its draws wrote it, depth ranges included) and stencil
    pass.depthAttachment.texture = depthRT;
    pass.depthAttachment.loadAction = MTLLoadActionLoad;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    pass.stencilAttachment.texture = stencilRT;
    pass.stencilAttachment.loadAction = MTLLoadActionLoad;
    pass.stencilAttachment.storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "texture projectors");
    [encoder setCullMode:MTLCullModeNone];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentTexture:zReadRT atIndex:0];  // GBufferZRead
    [encoder setFragmentTexture:normalRT atIndex:1];  // the G-buffer's normals
    [encoder setFragmentSamplerState:textureProjectionSampler atIndex:0];
    for (const LyN::K3D::TextureProjector* projector : kept) {
        // 0x4BD680, per projector: (its spot light, +0x10C: none of the game's has one; the SH sample
        // at its origin, which the pixel shader doesn't read) the screen rectangle, the stencil
        // volume, the constants (0x522550), the quad
        TextureProjectionUniforms uniforms{};
        std::copy(projector->worldToTexture.m, projector->worldToTexture.m + kMatrixFloats, uniforms.worldToTexture);
        screenRect(*projector, viewProjection, uniforms.rect);

        // 0x518D00: the rectangle's bit 0x02 cleared (0x518D30: state (0, 6), tech_QuadStencil,
        // the quad 0x4C30F0), as the device's +0x6C7C bit 3 is never set (0x5A2D00)
        [encoder setRenderPipelineState:quadStencilPass];
        [encoder setDepthStencilState:stencilClearVolume];
        [encoder setStencilReferenceValue:kStencilReferenceClear];
        [encoder setVertexBytes:uniforms.rect length:sizeof(uniforms.rect) atIndex:kStencilVertexBytesSlot];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];

        // 0x519420: the box mesh through the volume (0x5230C0: the box x 1.05 about its centre, the
        // origin + Z x (near + far) / 2, its axes scaled by the half extents) and the view's
        // projection (0xB6A550 with the renderer's +0x1A0), no culling (0x4AC7B0(0, 0)), state
        // (1, 7), tech_GeomStencil: bit 0x02 ends up set where a surface lies inside the box (an
        // odd number of its faces behind it)
        const f32 mid = (projector->nearPlane + projector->farPlane) * 0.5f;
        const f32 halfExtents[3] = {projector->halfWidth * kStencilBoxScale, projector->halfHeight * kStencilBoxScale,
                                    (projector->farPlane - projector->nearPlane) * 0.5f * kStencilBoxScale};
        f32 volume[kMatrixFloats] = {};

        for (int axis = 0; axis < 3; axis++)
            for (int i = 0; i < 3; i++) volume[4 * axis + i] = projector->matrix.m[4 * axis + i] * halfExtents[axis];
        for (int i = 0; i < 3; i++) volume[12 + i] = projector->matrix.m[8 + i] * mid + projector->matrix.m[12 + i];
        volume[15] = 1;
        f32 worldViewProjection[kMatrixFloats];
        worldViewProj(volume, worldViewProjection);
        [encoder setRenderPipelineState:geomStencilPass];
        [encoder setDepthStencilState:stencilVolume];
        [encoder setStencilReferenceValue:kStencilReferenceVolume];
        [encoder setVertexBuffer:boxMeshVertices offset:0 atIndex:0];
        [encoder setVertexBytes:worldViewProjection length:sizeof(worldViewProjection) atIndex:kStencilVertexBytesSlot];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:kBoxIndexCount
                             indexType:MTLIndexTypeUInt16
                           indexBuffer:boxMeshIndices
                     indexBufferOffset:0];
        stats.drawCalls += 2;

        // 0x4AB820(0x1D, 0, 5): blend 0x1D (SrcAlpha / InvSrcAlpha, RGB) and state (0, 5): the
        // pixels with bits 0x80 and 0x02
        [encoder setRenderPipelineState:textureProjectionPass];
        [encoder setDepthStencilState:stencilProjection];
        [encoder setStencilReferenceValue:kStencilReferenceProjection];
        const f32 inverseFade = 1.0f / std::clamp(projector->fadeFraction, f32(kMinFadeFraction), 1.0f);
        uniforms.alphaParams[0] = projector->alpha;
        uniforms.alphaParams[1] = -inverseFade;
        uniforms.alphaParams[2] = inverseFade;
        uniforms.projDirection[0] = -projector->matrix.m[8];
        uniforms.projDirection[1] = -projector->matrix.m[9];
        uniforms.projDirection[2] = -projector->matrix.m[10];
        uniforms.lightParam[0] = projector->lightParams[0];
        uniforms.lightParam[1] = projector->lightParams[1] * kPercentToFraction;
        uniforms.lightParam[2] = projector->lightParams[2];
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:2];
        [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:2];
        [encoder setFragmentTexture:texture(projector->texture, *assets) atIndex:2];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        stats.drawCalls++;
    }

    [encoder endEncoding];
}

}  // namespace Host::Render
