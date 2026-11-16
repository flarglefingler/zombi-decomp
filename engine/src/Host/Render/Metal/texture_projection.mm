// The texture projectors' pass (0x4BD490, the renderer's +0x2F1C): each projector the view keeps
// painted into the G-buffer's albedo and light parameters with core/textureProjection.fx's
// tech_TextureProjection_Deferred, after the opaque draws and the CrackDirt decals and before the
// lights (the G-buffer step 0x47FAF0), through a stencil volume: only the surfaces the G-buffer
// marked (bit 0x80, DrawItem::stencil) inside the projector's box take it. docs/gameplay/gore.md
// 6.3; the [I]s: docs/deviations.md T43.

#include "Render/Metal/renderer_impl.h"

namespace Host::Render {

namespace {

// core/textureProjection.metal's TextureProjectionUniforms
struct TextureProjectionUniforms {
    f32 worldToTexture[16];
    f32 rect[4];
    f32 alphaParams[4];
    f32 projDirection[4];
    f32 lightParam[4];
};

// 0x522D80: the box's screen rectangle, left, top, right, bottom in 0..1 (the top left the
// origin): its eight corners through the view's projection, the whole screen when one is behind
// the camera (clip z < 0). The clamps are the exe's, the bottom's included.
void screenRect(const LyN::K3D::TextureProjector& p, const Gear::Mat4& vp, f32 rect[4]) {
    const Gear::Vec3 x{p.matrix.m[0], p.matrix.m[1], p.matrix.m[2]}, y{p.matrix.m[4], p.matrix.m[5], p.matrix.m[6]},
        z{p.matrix.m[8], p.matrix.m[9], p.matrix.m[10]}, t{p.matrix.m[12], p.matrix.m[13], p.matrix.m[14]};
    f32 minX = 1, maxX = -1, minY = 1, maxY = -1;

    for (u32 i = 0; i < 8; i++) {
        const f32 lx = (i & 4) ? p.halfWidth : -p.halfWidth, ly = (i & 2) ? p.halfHeight : -p.halfHeight,
                  lz = (i & 1) ? p.farPlane : p.nearPlane;
        const Gear::Vec3 w{x.x * lx + y.x * ly + z.x * lz + t.x, x.y * lx + y.y * ly + z.y * lz + t.y,
                           x.z * lx + y.z * ly + z.z * lz + t.z};

        const auto clip = [&](int r) {
            return vp.at(r, 0) * w.x + vp.at(r, 1) * w.y + vp.at(r, 2) * w.z + vp.at(r, 3);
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

// The renderer's box mesh (+0x2F48, made by 0x484FB0 -> 0x4CE130(2.0)): the corners of a cube of
// side 2 about the origin, vertex c * 4 + b * 2 + a at ((a, c, b) - 0.5) * 2, and its 12
// triangles (DAT_00D30428)
constexpr f32 kBoxCorners[8][3] = {{-1, -1, -1}, {1, -1, -1}, {-1, -1, 1}, {1, -1, 1},
                                   {-1, 1, -1},  {1, 1, -1},  {-1, 1, 1},  {1, 1, 1}};
constexpr u16 kBoxTriangles[36] = {0, 2, 3, 3, 1, 0, 4, 5, 7, 7, 6, 4, 0, 1, 5, 5, 4, 0,
                                   1, 3, 7, 7, 5, 1, 3, 2, 6, 6, 7, 3, 2, 0, 4, 4, 6, 2};

// A depth-stencil state of 0x4ABA00's table, as 0x5BD6D0 turns it into D3D's: the depth test
// (no writes in these), the stencil the same on both faces (TWOSIDEDSTENCIL off)
id<MTLDepthStencilState> stencilState(id<MTLDevice> device, MTLCompareFunction depth, MTLCompareFunction func,
                                      MTLStencilOperation pass, MTLStencilOperation depthFail, u8 readMask,
                                      u8 writeMask) {
    MTLDepthStencilDescriptor* d = [MTLDepthStencilDescriptor new];
    d.depthCompareFunction = depth;
    d.depthWriteEnabled = NO;
    MTLStencilDescriptor* st = [MTLStencilDescriptor new];
    st.stencilCompareFunction = func;
    st.stencilFailureOperation = MTLStencilOperationKeep;
    st.depthFailureOperation = depthFail;
    st.depthStencilPassOperation = pass;
    st.readMask = readMask;
    st.writeMask = writeMask;
    d.frontFaceStencil = st;
    d.backFaceStencil = st;

    return [device newDepthStencilStateWithDescriptor:d];
}

}  // namespace

void Renderer::Impl::setupTextureProjection() {
    // The shader (0x4BDB50) and the blend (0x4BDAC0): SrcAlpha / InvSrcAlpha, write mask 0x777 (RGB
    // only), into RT0 = the albedo and RT1 = the light parameters (0x4BD580)
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = fn("core/textureProjection", "VS_TextureProjection");
    pd.fragmentFunction = fn("core/textureProjection", "PS_TextureProjection_Deferred");
    const MTLPixelFormat formats[2] = {kAlbedoFormat, kLightParamsFormat};
    for (int i = 0; i < 2; i++) {
        auto* c = pd.colorAttachments[i];
        c.pixelFormat = formats[i];
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    }

    pd.depthAttachmentPixelFormat = kDepthFormatMtl();
    pd.stencilAttachmentPixelFormat = kStencilFormat;
    NSError* error = nil;
    textureProjectionPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!textureProjectionPass)
        throw Gear::LoadError(std::string("texture projection pipeline: ") + error.localizedDescription.UTF8String);

    // The stencil volume's draws: core/utils.fx's tech_QuadStencil and tech_GeomStencil (renderer
    // +0x1388, +0x1389; 0x4829D0) with blend state 0x14 (no colour writes)
    for (int k = 0; k < 2; k++) {
        MTLRenderPipelineDescriptor* sd = [MTLRenderPipelineDescriptor new];
        sd.vertexFunction = fn("core/utils", k == 0 ? "vs_Main_QuadStencil" : "vs_Main_GeomStencil");
        sd.fragmentFunction = fn("core/utils", "ps_Main_Null");
        for (int i = 0; i < 2; i++) {
            sd.colorAttachments[i].pixelFormat = formats[i];
            sd.colorAttachments[i].writeMask = MTLColorWriteMaskNone;
        }

        sd.depthAttachmentPixelFormat = kDepthFormatMtl();
        sd.stencilAttachmentPixelFormat = kStencilFormat;
        id<MTLRenderPipelineState> ps = [device newRenderPipelineStateWithDescriptor:sd error:&error];
        if (!ps)
            throw Gear::LoadError(std::string("stencil volume pipeline: ") + error.localizedDescription.UTF8String);
        (k == 0 ? quadStencilPass : geomStencilPass) = ps;
    }

    // Depth-stencil state (0, 6) (0x518E00): depth ALWAYS; stencil ALWAYS, REPLACE with 0 into bit
    // 0x02. (1, 7) (0x518EC0): depth LESSEQUAL; stencil ALWAYS, INVERT bit 0x02 where the depth test
    // fails, read mask 0x01. (0, 5) (0x519000): depth ALWAYS; stencil EQUAL to 0x82 under read mask
    // 0x82, ZERO on pass under write mask 0x02 when the device's +0x6C7C bit 3 is set (0x5A2D00),
    // which nothing sets (0x59FDF0 clears it): write mask 0.
    stencilClearVolume = stencilState(device, MTLCompareFunctionAlways, MTLCompareFunctionAlways,
                                      MTLStencilOperationReplace, MTLStencilOperationKeep, 0x00, 0x02);
    stencilVolume = stencilState(device, MTLCompareFunctionLessEqual, MTLCompareFunctionAlways, MTLStencilOperationKeep,
                                 MTLStencilOperationInvert, 0x01, 0x02);
    stencilProjection = stencilState(device, MTLCompareFunctionAlways, MTLCompareFunctionEqual, MTLStencilOperationZero,
                                     MTLStencilOperationKeep, 0x82, 0x00);
    boxMeshVertices = [device newBufferWithBytes:kBoxCorners
                                          length:sizeof(kBoxCorners)
                                         options:MTLResourceStorageModeShared];
    boxMeshIndices = [device newBufferWithBytes:kBoxTriangles
                                         length:sizeof(kBoxTriangles)
                                        options:MTLResourceStorageModeShared];

    // Sampler state 8: bilinear, address 4 (D3DTADDRESS_BORDER). [I] Its border colour (taken as the
    // default 0, transparent black) and its mip filter (none: the base level)
    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
    sd.sAddressMode = MTLSamplerAddressModeClampToBorderColor;
    sd.tAddressMode = MTLSamplerAddressModeClampToBorderColor;
    sd.borderColor = MTLSamplerBorderColorTransparentBlack;
    textureProjectionSampler = [device newSamplerStateWithDescriptor:sd];
}

void Renderer::Impl::setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors) {
    textureProjectors = projectors;
}

void Renderer::Impl::encodeTextureProjection(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Gear::Mat4& vp,
                                             FrameStats& stats) {
    // The view's projectors: those of the sectors it reaches whose box is inside the volumes it
    // reaches them through (0x47D820), collected into its list (0x4A93C0). [I] The box tested as its
    // world bounds, the list in the projectors' id order
    std::vector<const LyN::K3D::TextureProjector*> kept;
    for (const LyN::K3D::TextureProjector& p : textureProjectors) {
        const LyN::K3D::WorldBox box = p.worldBox();
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits against the masks
        if (!sectorView.acceptsBox(p.sectors, box.center - box.half, box.center + box.half)) continue;
        if (!assets || !texture(p.texture, *assets)) continue;
        kept.push_back(&p);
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
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "texture projectors");
    [enc setCullMode:MTLCullModeNone];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentTexture:zReadRT atIndex:0];   // GBufferZRead
    [enc setFragmentTexture:normalRT atIndex:1];  // the G-buffer's normals
    [enc setFragmentSamplerState:textureProjectionSampler atIndex:0];
    for (const LyN::K3D::TextureProjector* p : kept) {
        // 0x4BD680, per projector: (its spot light, +0x10C: none of the game's has one; the SH sample
        // at its origin, which the pixel shader doesn't read) the screen rectangle, the stencil
        // volume, the constants (0x522550), the quad
        TextureProjectionUniforms u{};
        std::copy(p->worldToTexture.m, p->worldToTexture.m + 16, u.worldToTexture);
        screenRect(*p, vp, u.rect);

        // 0x518D00: the rectangle's bit 0x02 cleared (0x518D30: state (0, 6), tech_QuadStencil,
        // the quad 0x4C30F0), as the device's +0x6C7C bit 3 is never set (0x5A2D00)
        [enc setRenderPipelineState:quadStencilPass];
        [enc setDepthStencilState:stencilClearVolume];
        [enc setStencilReferenceValue:0];
        [enc setVertexBytes:u.rect length:sizeof(u.rect) atIndex:3];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];

        // 0x519420: the box mesh through the volume (0x5230C0: the box x 1.05 about its centre, the
        // origin + Z x (near + far) / 2, its axes scaled by the half extents) and the view's
        // projection (0xB6A550 with the renderer's +0x1A0), no culling (0x4AC7B0(0, 0)), state
        // (1, 7), tech_GeomStencil: bit 0x02 ends up set where a surface lies inside the box (an
        // odd number of its faces behind it)
        const f32 mid = (p->nearPlane + p->farPlane) * 0.5f;
        const f32 half[3] = {p->halfWidth * 1.05f, p->halfHeight * 1.05f, (p->farPlane - p->nearPlane) * 0.5f * 1.05f};
        f32 volume[16] = {};

        for (int a = 0; a < 3; a++)
            for (int i = 0; i < 3; i++) volume[4 * a + i] = p->matrix.m[4 * a + i] * half[a];
        for (int i = 0; i < 3; i++) volume[12 + i] = p->matrix.m[8 + i] * mid + p->matrix.m[12 + i];
        volume[15] = 1;
        f32 wvp[16];
        worldViewProj(volume, wvp);
        [enc setRenderPipelineState:geomStencilPass];
        [enc setDepthStencilState:stencilVolume];
        [enc setStencilReferenceValue:3];
        [enc setVertexBuffer:boxMeshVertices offset:0 atIndex:0];
        [enc setVertexBytes:wvp length:sizeof(wvp) atIndex:3];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:36
                         indexType:MTLIndexTypeUInt16
                       indexBuffer:boxMeshIndices
                 indexBufferOffset:0];
        stats.drawCalls += 2;

        // 0x4AB820(0x1D, 0, 5): blend 0x1D (SrcAlpha / InvSrcAlpha, RGB) and state (0, 5): the
        // pixels with bits 0x80 and 0x02
        [enc setRenderPipelineState:textureProjectionPass];
        [enc setDepthStencilState:stencilProjection];
        [enc setStencilReferenceValue:0x82];
        const f32 k = 1.0f / std::clamp(p->fadeFraction, 0.01f, 1.0f);
        u.alphaParams[0] = p->alpha;
        u.alphaParams[1] = -k;
        u.alphaParams[2] = k;
        u.projDirection[0] = -p->matrix.m[8];
        u.projDirection[1] = -p->matrix.m[9];
        u.projDirection[2] = -p->matrix.m[10];
        u.lightParam[0] = p->lightParams[0];
        u.lightParam[1] = p->lightParams[1] * 0.01f;
        u.lightParam[2] = p->lightParams[2];
        [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
        [enc setFragmentTexture:texture(p->texture, *assets) atIndex:2];
        [enc drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        stats.drawCalls++;
    }

    [enc endEncoding];
}

}  // namespace Host::Render
